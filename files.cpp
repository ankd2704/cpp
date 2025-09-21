// file_manager.cpp
// Compile: g++ -std=c++17 -O2 file_manager.cpp -o file_manager

#include <bits/stdc++.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

static const std::string VERSION_ROOT = ".fvm_versions";

// Utility helpers -----------------------------------------------------------
std::string now_timestamp() {
    using namespace std::chrono;
    auto t = system_clock::now();
    auto tt = system_clock::to_time_t(t);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    auto ms = duration_cast<milliseconds>(t.time_since_epoch()) % 1000;
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y%m%dT%H%M%S") << std::setw(3) << std::setfill('0') << ms.count();
    return oss.str(); // e.g., 20250922T153045123
}

std::string encode_path_for_fs(const fs::path &p) {
    // Replace path separators with '|' to get a filesystem-safe single folder name.
    // Also replace ':' for Windows drive letters.
    std::string s = p.string();
    for (char &c : s) {
        if (c == '/' || c == '\\') c = '|';
        else if (c == ':') c = '_';
    }
    return s;
}

void throw_if_fs_error(bool cond, const std::string &msg) {
    if (!cond) {
        throw std::runtime_error(msg);
    }
}

// Read file fully into string
std::string slurp_file(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open file for reading: " + p.string());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Write string to file (atomic via temp + rename if possible)
void write_file_atomic(const fs::path &p, const std::string &content) {
    fs::path tmp = p;
    tmp += ".tmp_fvm";
    {
        std::ofstream out(tmp, std::ios::binary);
        if (!out) throw std::runtime_error("Cannot open file for writing: " + tmp.string());
        out << content;
        out.close();
    }
    std::error_code ec;
    fs::rename(tmp, p, ec);
    if (ec) { // fallback to copy
        fs::copy_file(tmp, p, fs::copy_options::overwrite_existing, ec);
        fs::remove(tmp);
        if (ec) throw std::runtime_error("Failed to write file: " + p.string() + " (" + ec.message() + ")");
    }
}

// Ensure parent directories exist
void ensure_parent_dir(const fs::path &p) {
    if (p.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
        if (ec) throw std::runtime_error("Failed to create parent directories: " + ec.message());
    }
}

// Version manager -----------------------------------------------------------
struct VersionManager {
    // Find version root for the directory (we keep version root in the directory itself)
    static fs::path versions_root_for(const fs::path &target_file) {
        fs::path dir = target_file.parent_path();
        return dir / VERSION_ROOT;
    }

    static bool versioning_enabled_for(const fs::path &target_file) {
        fs::path root = versions_root_for(target_file);
        return fs::exists(root) && fs::is_directory(root);
    }

    static void enable_versioning(const fs::path &dir) {
        if (!fs::exists(dir)) throw std::runtime_error("Directory does not exist: " + dir.string());
        if (!fs::is_directory(dir)) throw std::runtime_error("Not a directory: " + dir.string());
        fs::path vr = dir / VERSION_ROOT;
        std::error_code ec;
        fs::create_directories(vr, ec);
        if (ec) throw std::runtime_error("Could not enable versioning: " + ec.message());
        std::cout << "Versioning enabled for " << dir << " (store: " << vr << ")\n";
    }

    static void disable_versioning(const fs::path &dir) {
        fs::path vr = dir / VERSION_ROOT;
        if (!fs::exists(vr)) {
            std::cout << "Versioning not enabled at " << dir << "\n";
            return;
        }
        // We don't delete versions automatically; optionally we could
        std::cout << "Versioning marker exists at " << vr << ". Remove manually to purge.\n";
    }

    static fs::path version_dir_for_file(const fs::path &target_file) {
        fs::path root = versions_root_for(target_file);
        std::string enc = encode_path_for_fs(target_file.filename());
        // To isolate multiple files with same filename in same dir, we include parent folder name encoded as well
        std::string enc_full = encode_path_for_fs(target_file);
        return root / enc_full;
    }

    static void record_version_before_change(const fs::path &target_file) {
        try {
            if (!fs::exists(target_file)) return; // nothing to save
            if (!versioning_enabled_for(target_file)) return;

            fs::path vdir = version_dir_for_file(target_file);
            std::error_code ec;
            fs::create_directories(vdir, ec);
            if (ec) throw std::runtime_error("Failed to create version dir: " + ec.message());

            std::string ts = now_timestamp();
            fs::path verfile = vdir / ts;
            fs::copy_file(target_file, verfile, fs::copy_options::overwrite_existing, ec);
            if (ec) throw std::runtime_error("Failed to copy version: " + ec.message());

            // Append to manifest
            fs::path manifest = vdir / "manifest.txt";
            std::ofstream m(manifest, std::ios::app);
            if (!m) throw std::runtime_error("Cannot open manifest: " + manifest.string());
            m << ts << " " << verfile.filename().string() << "\n";
            m.close();
        } catch (const std::exception &e) {
            // don't crash file ops because versioning failed; just warn
            std::cerr << "Warning: versioning failed for " << target_file << ": " << e.what() << "\n";
        }
    }

    static std::vector<std::pair<std::string, fs::path>> list_versions(const fs::path &target_file) {
        std::vector<std::pair<std::string, fs::path>> out;
        if (!versioning_enabled_for(target_file)) return out;
        fs::path vdir = version_dir_for_file(target_file);
        fs::path manifest = vdir / "manifest.txt";
        if (!fs::exists(manifest)) return out;
        std::ifstream m(manifest);
        std::string line;
        while (std::getline(m, line)) {
            if (line.empty()) continue;
            std::istringstream iss(line);
            std::string ts, fn;
            if (!(iss >> ts >> fn)) continue;
            fs::path verfile = vdir / fn;
            if (fs::exists(verfile)) out.emplace_back(ts, verfile);
        }
        // sort by timestamp ascending (manifest already appended in chronological order)
        return out;
    }

    static void show_versions(const fs::path &target_file) {
        auto vs = list_versions(target_file);
        if (vs.empty()) {
            std::cout << "No versions for " << target_file << "\n";
            return;
        }
        std::cout << "Versions for " << target_file << ":\n";
        for (size_t i = 0; i < vs.size(); ++i) {
            std::cout << i+1 << ". " << vs[i].first << " -> " << vs[i].second.filename().string() << "\n";
        }
    }

    static void revert_to(const fs::path &target_file, const std::string &timestamp) {
        if (!versioning_enabled_for(target_file)) throw std::runtime_error("Versioning not enabled for this file's directory.");
        fs::path vdir = version_dir_for_file(target_file);
        fs::path verfile = vdir / timestamp;
        if (!fs::exists(verfile)) {
            // Try manifest lookup: manifest stores filenames which may be timestamp strings
            fs::path manifest = vdir / "manifest.txt";
            if (fs::exists(manifest)) {
                std::ifstream m(manifest);
                std::string line;
                bool found = false;
                while (std::getline(m, line)) {
                    std::istringstream iss(line);
                    std::string ts, fn;
                    if (!(iss >> ts >> fn)) continue;
                    if (ts == timestamp) { verfile = vdir / fn; found = true; break; }
                }
                if (!found || !fs::exists(verfile)) throw std::runtime_error("Version not found: " + timestamp);
            } else {
                throw std::runtime_error("Version not found: " + timestamp);
            }
        }
        // Backup current version before revert
        record_version_before_change(target_file);
        // Copy selected version file back to target location
        ensure_parent_dir(target_file);
        std::error_code ec;
        fs::copy_file(verfile, target_file, fs::copy_options::overwrite_existing, ec);
        if (ec) throw std::runtime_error("Failed to revert file: " + ec.message());
        std::cout << "Reverted " << target_file << " to version " << timestamp << "\n";
    }
};

// Command implementations ----------------------------------------------------
void cmd_create(const std::vector<std::string> &args) {
    if (args.size() < 2) throw std::runtime_error("Usage: create <path> [content]");
    fs::path p = args[1];
    if (fs::exists(p)) throw std::runtime_error("File already exists: " + p.string());
    ensure_parent_dir(p);
    std::string content = "";
    if (args.size() >= 3) {
        content = args[2];
    }
    // create file
    write_file_atomic(p, content);
    // if versioning enabled, record created file as a version snapshot (post-create)
    try {
        if (VersionManager::versioning_enabled_for(p)) {
            // We record post-creation snapshot as a version for initial state
            fs::path vdir = VersionManager::version_dir_for_file(p);
            std::error_code ec;
            fs::create_directories(vdir, ec);
            std::string ts = now_timestamp();
            fs::path verfile = vdir / ts;
            fs::copy_file(p, verfile, fs::copy_options::overwrite_existing, ec);
            fs::path manifest = vdir / "manifest.txt";
            std::ofstream m(manifest, std::ios::app);
            m << ts << " " << verfile.filename().string() << "\n";
        }
    } catch (...) {
        // ignore
    }
    std::cout << "Created: " << p << "\n";
}

void cmd_read(const std::vector<std::string> &args) {
    if (args.size() != 2) throw std::runtime_error("Usage: read <path>");
    fs::path p = args[1];
    if (!fs::exists(p)) throw std::runtime_error("File does not exist: " + p.string());
    if (fs::is_directory(p)) throw std::runtime_error("Path is a directory: " + p.string());
    std::string content = slurp_file(p);
    std::cout << content;
    if (content.empty() || content.back() != '\n') std::cout << "\n";
}

void cmd_update(const std::vector<std::string> &args) {
    if (args.size() < 3) throw std::runtime_error("Usage: update <path> --append|--overwrite <content>");
    fs::path p = args[1];
    std::string mode = args[2];
    if (mode != "--append" && mode != "--overwrite") throw std::runtime_error("Use --append or --overwrite");
    if (args.size() < 4) throw std::runtime_error("Missing content");
    std::string content = args[3];

    // record previous version before changing
    VersionManager::record_version_before_change(p);

    if (!fs::exists(p) && mode == "--append") {
        ensure_parent_dir(p);
        write_file_atomic(p, content);
    } else if (!fs::exists(p) && mode == "--overwrite") {
        ensure_parent_dir(p);
        write_file_atomic(p, content);
    } else {
        if (fs::is_directory(p)) throw std::runtime_error("Path is directory: " + p.string());
        if (mode == "--append") {
            std::ofstream out(p, std::ios::binary | std::ios::app);
            if (!out) throw std::runtime_error("Cannot open file for append: " + p.string());
            out << content;
            out.close();
        } else {
            write_file_atomic(p, content);
        }
    }
    std::cout << "Updated: " << p << "\n";
}

void cmd_delete(const std::vector<std::string> &args) {
    if (args.size() != 2) throw std::runtime_error("Usage: delete <path>");
    fs::path p = args[1];
    if (!fs::exists(p)) throw std::runtime_error("No such file: " + p.string());
    if (fs::is_directory(p)) {
        std::error_code ec;
        fs::remove_all(p, ec);
        if (ec) throw std::runtime_error("Failed to remove directory: " + ec.message());
        std::cout << "Removed directory: " << p << "\n";
    } else {
        // record version before deletion
        VersionManager::record_version_before_change(p);
        std::error_code ec;
        fs::remove(p, ec);
        if (ec) throw std::runtime_error("Failed to delete file: " + ec.message());
        std::cout << "Deleted: " << p << "\n";
    }
}

void cmd_list(const std::vector<std::string> &args) {
    if (args.size() < 2) throw std::runtime_error("Usage: list <dir> [--recursive]");
    fs::path dir = args[1];
    bool rec = false;
    if (args.size() >= 3 && args[2] == "--recursive") rec = true;
    if (!fs::exists(dir)) throw std::runtime_error("Directory does not exist: " + dir.string());
    if (!fs::is_directory(dir)) throw std::runtime_error("Not a directory: " + dir.string());
    if (rec) {
        for (auto &it : fs::recursive_directory_iterator(dir)) {
            std::cout << it.path().string() << (fs::is_directory(it) ? "/" : "") << "\n";
        }
    } else {
        for (auto &it : fs::directory_iterator(dir)) {
            std::cout << it.path().string() << (fs::is_directory(it) ? "/" : "") << "\n";
        }
    }
}

void cmd_link(const std::vector<std::string> &args) {
    // link --hard target linkpath
    if (args.size() != 4) throw std::runtime_error("Usage: link --hard|--soft <target> <linkpath>");
    std::string kind = args[1];
    fs::path target = args[2];
    fs::path linkpath = args[3];
    if (!fs::exists(target)) throw std::runtime_error("Target does not exist: " + target.string());
    ensure_parent_dir(linkpath);
    std::error_code ec;
    if (kind == "--hard") {
        fs::create_hard_link(target, linkpath, ec);
        if (ec) throw std::runtime_error("Failed to create hard link: " + ec.message());
        std::cout << "Created hard link: " << linkpath << " -> " << target << "\n";
    } else if (kind == "--soft") {
        // create_symlink requires different API on Windows vs POSIX; std::filesystem has create_symlink/create_directory_symlink
        if (fs::is_directory(target)) {
            fs::create_directory_symlink(target, linkpath, ec);
        } else {
            fs::create_symlink(target, linkpath, ec);
        }
        if (ec) throw std::runtime_error("Failed to create symlink: " + ec.message());
        std::cout << "Created symbolic link: " << linkpath << " -> " << target << "\n";
    } else throw std::runtime_error("Unknown link type: " + kind);
}

void cmd_enable_versioning(const std::vector<std::string> &args) {
    if (args.size() != 2) throw std::runtime_error("Usage: enable-versioning <dir>");
    fs::path dir = args[1];
    VersionManager::enable_versioning(dir);
}

void cmd_disable_versioning(const std::vector<std::string> &args) {
    if (args.size() != 2) throw std::runtime_error("Usage: disable-versioning <dir>");
    fs::path dir = args[1];
    VersionManager::disable_versioning(dir);
}

void cmd_versions(const std::vector<std::string> &args) {
    if (args.size() != 2) throw std::runtime_error("Usage: versions <path>");
    fs::path p = args[1];
    VersionManager::show_versions(p);
}

void cmd_revert(const std::vector<std::string> &args) {
    if (args.size() != 3) throw std::runtime_error("Usage: revert <path> <version-timestamp>");
    fs::path p = args[1];
    std::string ts = args[2];
    VersionManager::revert_to(p, ts);
}

void cmd_batch(const std::vector<std::string> &args) {
    if (args.size() != 2) throw std::runtime_error("Usage: batch <commands-file>");
    fs::path batchfile = args[1];
    if (!fs::exists(batchfile)) throw std::runtime_error("Batch file not found: " + batchfile.string());
    std::ifstream in(batchfile);
    std::string line;
    int line_no = 0;
    while (std::getline(in, line)) {
        ++line_no;
        if (line.empty()) continue;
        // simple parse: split by whitespace but allow quoted strings
        std::vector<std::string> tokens;
        std::istringstream iss(line);
        std::string token;
        bool inq = false;
        std::string accum;
        while (iss >> std::noskipws >> token) {
            char c = token[0];
            if (c == '"') {
                if (!inq) { inq = true; accum.clear(); if (token.size() > 1) accum.append(token.substr(1)); }
                else { inq = false; if (token.size() > 1) accum.append(token.substr(1)); tokens.push_back(accum); }
            } else if (inq) {
                accum.push_back(c);
            } else {
                if (std::isspace((unsigned char)c)) {
                    // skip
                } else {
                    // read rest normally
                    iss >> std::ws;
                    std::string rest;
                    std::getline(iss, rest);
                    std::istringstream rr(std::string(1,c) + rest);
                    std::string t2;
                    while (rr >> t2) tokens.push_back(t2);
                    break;
                }
            }
        }
        // fallback: naive split on spaces
        if (tokens.empty()) {
            std::istringstream s2(line);
            std::string t;
            while (s2 >> t) tokens.push_back(t);
        }
        // dispatch command
        try {
            // reuse main dispatch below by calling a function map - to avoid duplication we'll call a lambda here
            auto dispatch = [&](const std::vector<std::string>& a){
                // map commands
                if (a.empty()) return;
                std::string cmd = a[0];
                if (cmd == "create") cmd_create(a);
                else if (cmd == "read") cmd_read(a);
                else if (cmd == "update") cmd_update(a);
                else if (cmd == "delete") cmd_delete(a);
                else if (cmd == "list") cmd_list(a);
                else if (cmd == "link") cmd_link(a);
                else if (cmd == "enable-versioning") cmd_enable_versioning(a);
                else if (cmd == "disable-versioning") cmd_disable_versioning(a);
                else if (cmd == "versions") cmd_versions(a);
                else if (cmd == "revert") cmd_revert(a);
                else if (cmd == "batch") throw std::runtime_error("Nested batch not supported");
                else std::cerr << "Unknown command in batch: " << cmd << "\n";
            };
            dispatch(tokens);
        } catch (const std::exception &e) {
            std::cerr << "Batch line " << line_no << " failed: " << e.what() << "\n";
        }
    }
    std::cout << "Batch processing complete.\n";
}

// Simple help output
void print_help() {
    std::cout <<
    "File Manager CLI - commands:\n"
    "  create <path> [content]                 - create file with optional content\n"
    "  read <path>                             - print file content\n"
    "  update <path> --append|--overwrite <content> - append or overwrite content\n"
    "  delete <path>                           - delete file or directory\n"
    "  list <dir> [--recursive]                - list directory\n"
    "  link --hard|--soft <target> <linkpath>  - create hard or symbolic link\n"
    "  enable-versioning <dir>                 - enable versioning in dir (creates .fvm_versions)\n"
    "  disable-versioning <dir>                - hint about disabling; does not remove data\n"
    "  versions <path>                         - list versions for a file\n"
    "  revert <path> <timestamp>               - revert file to given version timestamp\n"
    "  batch <commands-file>                   - run commands from file (one per line)\n"
    "  help                                    - this message\n";
}

// Main dispatcher -----------------------------------------------------------
int main(int argc, char** argv) {
    try {
        if (argc < 2) { print_help(); return 0; }
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);

        std::string cmd = args[0];
        if (cmd == "help") { print_help(); return 0; }
        if (cmd == "create") cmd_create(args);
        else if (cmd == "read") cmd_read(args);
        else if (cmd == "update") cmd_update(args);
        else if (cmd == "delete") cmd_delete(args);
        else if (cmd == "list") cmd_list(args);
        else if (cmd == "link") cmd_link(args);
        else if (cmd == "enable-versioning") cmd_enable_versioning(args);
        else if (cmd == "disable-versioning") cmd_disable_versioning(args);
        else if (cmd == "versions") cmd_versions(args);
        else if (cmd == "revert") cmd_revert(args);
        else if (cmd == "batch") cmd_batch(args);
        else throw std::runtime_error("Unknown command: " + cmd);
    } catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
