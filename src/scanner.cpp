#include "scanner.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <regex>
#include <sstream>
#include <unistd.h>

namespace pm {
namespace {

// Ejecuta un comando y devuelve su salida estándar completa.
std::string run(const std::string& cmd) {
    std::string out;
    FILE* pipe = ::popen(cmd.c_str(), "r");
    if (!pipe) return out;
    std::array<char, 4096> buf;
    size_t n;
    while ((n = ::fread(buf.data(), 1, buf.size(), pipe)) > 0)
        out.append(buf.data(), n);
    ::pclose(pipe);
    return out;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

// Lee /proc/<pid>/comm (nombre corto del proceso).
std::string read_comm(int pid) {
    std::ifstream f("/proc/" + std::to_string(pid) + "/comm");
    std::string s;
    std::getline(f, s);
    return s;
}

// Lee /proc/<pid>/cmdline (args separados por NUL -> los unimos con espacios).
std::string read_cmdline(int pid) {
    std::ifstream f("/proc/" + std::to_string(pid) + "/cmdline", std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    std::string raw = ss.str();
    std::string out;
    for (char c : raw) out += (c == '\0') ? ' ' : c;
    return trim(out);
}

// Lee el directorio de trabajo del proceso vía /proc/<pid>/cwd.
std::string read_cwd(int pid) {
    char buf[4096];
    std::string link = "/proc/" + std::to_string(pid) + "/cwd";
    ssize_t n = ::readlink(link.c_str(), buf, sizeof(buf) - 1);
    if (n <= 0) return "";
    buf[n] = '\0';
    return buf;
}

// Completa los datos de un contenedor docker a partir del puerto publicado.
void fill_docker(PortInfo& info) {
    std::string out = run(
        "docker ps --filter publish=" + std::to_string(info.port) +
        " --format '{{.Names}}\t{{.Image}}' 2>/dev/null");
    out = trim(out);
    if (out.empty()) return;
    auto tab = out.find('\t');
    info.is_docker = true;
    info.container = (tab == std::string::npos) ? out : out.substr(0, tab);
    info.image = (tab == std::string::npos) ? "" : out.substr(tab + 1);
}

}  // namespace

std::map<int, PortInfo> scan_ports(int start, int end) {
    std::map<int, PortInfo> result;

    // Una sola llamada a ss para todos los sockets TCP en LISTEN.
    // -H sin cabecera, -t TCP, -n numérico, -l listening, -p con procesos.
    std::string out = run("ss -Htnlp 2>/dev/null");

    static const std::regex pid_re("pid=([0-9]+)");
    static const std::regex app_re("\"([^\"]+)\",pid=");

    std::istringstream lines(out);
    std::string line;
    while (std::getline(lines, line)) {
        // Tokenizamos por espacios; el campo 3 (0-based) es Local Address:Port.
        std::istringstream ls(line);
        std::string tok;
        std::string local;
        int idx = 0;
        while (ls >> tok) {
            if (idx == 3) { local = tok; break; }
            ++idx;
        }
        if (local.empty()) continue;

        auto colon = local.rfind(':');
        if (colon == std::string::npos) continue;
        int port = 0;
        try {
            port = std::stoi(local.substr(colon + 1));
        } catch (...) {
            continue;
        }
        if (port < start || port > end) continue;
        if (result.count(port)) continue;  // ya lo tomamos (ipv4/ipv6)

        std::smatch m;
        int pid = 0;
        if (std::regex_search(line, m, pid_re)) pid = std::stoi(m[1]);

        PortInfo info;
        info.port = port;
        info.pid = pid;

        // Nombre desde ss como respaldo (sirve aunque no podamos leer /proc).
        if (std::regex_search(line, m, app_re)) info.app = m[1];

        if (pid > 0) {
            std::string comm = read_comm(pid);
            if (!comm.empty()) info.app = comm;
            std::string cmd = read_cmdline(pid);
            if (!cmd.empty()) info.cmd = cmd;
            info.cwd = read_cwd(pid);
        }
        if (info.cmd.empty()) info.cmd = info.app;

        // Detección de docker: el proceso que escucha es docker-proxy/dockerd.
        if (info.app.find("docker-proxy") != std::string::npos ||
            info.app.find("dockerd") != std::string::npos) {
            fill_docker(info);
        }

        result[port] = std::move(info);
    }

    return result;
}

}  // namespace pm
