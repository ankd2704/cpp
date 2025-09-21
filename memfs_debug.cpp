// memfs_debug.cpp
// Debug-friendly in-memory filesystem
// Compile: g++ -std=c++17 -O0 -g memfs_debug.cpp -o memfs_debug.exe

#include <bits/stdc++.h>
using namespace std;
struct Node;
using NodePtr = shared_ptr<Node>;
struct Node {
    string name;
    bool is_dir = false;
    weak_ptr<Node> parent;
    unordered_map<string, NodePtr> children;
    string content; // use string for byte storage
    Node(string n = "", bool d = false): name(n), is_dir(d) {}
};

class InMemoryFS {
public:
    InMemoryFS(){ root = make_shared<Node>("/", true); }

    void mkdir(const string &path) {
        auto [p, nm] = resolve(path, true, true);
        if (!p) throw runtime_error("mkdir: invalid parent");
        if (p->children.count(nm)) {
            if (!p->children[nm]->is_dir) throw runtime_error("mkdir: file exists");
            return;
        }
        auto nd = make_shared<Node>(nm, true);
        nd->parent = p;
        p->children[nm] = nd;
    }

    void create_file(const string &path) {
        auto [p, nm] = resolve(path, true, true);
        if (!p) throw runtime_error("create_file: invalid parent");
        if (p->children.count(nm)) {
            if (p->children[nm]->is_dir) throw runtime_error("create_file: directory exists");
            return;
        }
        auto f = make_shared<Node>(nm, false);
        f->parent = p;
        p->children[nm] = f;
    }

    void write(const string &path, const string &data, long long offset = -1) {
        create_file(path);
        auto [node, nm] = resolve(path);
        if (!node || node->is_dir) throw runtime_error("write: file not found");
        if (offset < 0) offset = (long long)node->content.size();
        if ((size_t)offset > node->content.size()) node->content.resize(offset, '\0'); // zero-fill
        size_t end = (size_t)offset + data.size();
        if (end > node->content.size()) node->content.resize(end, '\0');
        // safe copy
        for (size_t i = 0; i < data.size(); ++i) node->content[(size_t)offset + i] = data[i];
    }

    string read_str(const string &path, size_t offset = 0, size_t length = string::npos) {
        auto [node, nm] = resolve(path);
        if (!node || node->is_dir) throw runtime_error("read: file not found");
        if (offset >= node->content.size()) return {};
        size_t end = (length == string::npos) ? node->content.size() : min(node->content.size(), offset + length);
        return node->content.substr(offset, end - offset);
    }

    vector<string> ls(const string &path = "/") {
        auto [node, nm] = resolve(path);
        if (!node) throw runtime_error("ls: not found");
        if (!node->is_dir) return { node->name };
        vector<string> out;
        for (auto &kv : node->children) out.push_back(kv.first);
        sort(out.begin(), out.end());
        return out;
    }

private:
    NodePtr root;

    static vector<string> split(const string &p) {
        vector<string> parts; string cur;
        for (char c : p) {
            if (c == '/') { if (!cur.empty()) { parts.push_back(cur); cur.clear(); } }
            else cur.push_back(c);
        }
        if (!cur.empty()) parts.push_back(cur);
        return parts;
    }

    pair<NodePtr,string> resolve(const string &path, bool create_missing=false, bool stop_before_leaf=false) {
        if (path.empty() || path[0] != '/') throw runtime_error("Only absolute paths allowed");
        if (path == "/") {
            if (stop_before_leaf) return {nullptr, ""};
            return {root, "/"};
        }
        vector<string> parts = split(path);
        NodePtr cur = root;
        for (size_t i = 0; i < parts.size(); ++i) {
            const string &part = parts[i];
            if (stop_before_leaf && i == parts.size()-1) return {cur, part};
            auto it = cur->children.find(part);
            if (it == cur->children.end()) {
                if (create_missing) {
                    auto nd = make_shared<Node>(part, true);
                    nd->parent = cur;
                    cur->children[part] = nd;
                    cur = nd;
                } else return {nullptr, ""};
            } else cur = it->second;
            if (!cur->is_dir && i+1 < parts.size()) return {nullptr, ""};
        }
        return {cur, cur->name};
    }
};

// Helper: produce safe printable representation: print ASCII printable as-is, others as \xHH
string printable_repr(const string &s) {
    string out;
    out.reserve(s.size()*4);
    for (unsigned char c : s) {
        if (c >= 32 && c <= 126) out.push_back((char)c);
        else {
            char buf[5];
            sprintf(buf, "\\x%02X", c);
            out += buf;
        }
    }
    return out;
}

void print_hex(const string &s) {
    cout << "size=" << s.size() << "  hex=[";
    for (size_t i=0;i<s.size();++i) {
        if (i) cout << " ";
        printf("%02X", (unsigned char)s[i]);
    }
    cout << "]\n";
}

int main() {
    InMemoryFS fs;
    try {
        cout << "Creating /a/b and file and writing 'hello'\n";
        fs.mkdir("/a/b");
        fs.create_file("/a/b/f.txt");
        fs.write("/a/b/f.txt", "hello");
        string r1 = fs.read_str("/a/b/f.txt");
        cout << "read /a/b/f.txt (printable): " << printable_repr(r1) << "\n";
        print_hex(r1);

        cout << "Writing 'XYZ' at offset 2\n";
        fs.write("/a/b/f.txt", "XYZ", 2);
        string r2 = fs.read_str("/a/b/f.txt");
        cout << "after write offset 2 (printable): " << printable_repr(r2) << "\n";
        print_hex(r2);

        cout << "ls /a/b: ";
        for (auto &s : fs.ls("/a/b")) cout << s << " ";
        cout << "\n";
    } catch (const exception &ex) {
        cerr << "ERROR: " << ex.what() << "\n";
    }
    return 0;
}
