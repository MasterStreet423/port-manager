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

// Lee /proc/<pid>/environ (KEY=VALUE separados por NUL) a un mapa.
std::map<std::string, std::string> read_environ(int pid) {
    std::map<std::string, std::string> env;
    std::ifstream f("/proc/" + std::to_string(pid) + "/environ", std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    std::string raw = ss.str();
    size_t start = 0;
    while (start < raw.size()) {
        size_t nul = raw.find('\0', start);
        if (nul == std::string::npos) nul = raw.size();
        std::string kv = raw.substr(start, nul - start);
        auto eq = kv.find('=');
        if (eq != std::string::npos) env[kv.substr(0, eq)] = kv.substr(eq + 1);
        start = nul + 1;
    }
    return env;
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

// Enumera los contenedores docker en ejecución y, por cada puerto de host
// publicado dentro del rango, devuelve un PortInfo marcado como docker.
//
// A diferencia de la detección vía docker-proxy en /ss, esto no depende de que
// exista un proceso escuchando: cubre `userland-proxy: false` (el reenvío lo
// hace iptables y ss no ve ningún listener) y docker rootless.
std::map<int, PortInfo> scan_docker(int start, int end) {
    std::map<int, PortInfo> result;
    std::string out =
        run("docker ps --format '{{.Names}}\t{{.Image}}\t{{.Ports}}' 2>/dev/null");

    // El campo Ports luce así:
    //   "0.0.0.0:8080->80/tcp, :::8080->80/tcp, 9000/tcp"
    // El puerto de host es el número entre el último ':' y '->'.
    static const std::regex host_port_re(R"(:(\d+)->)");

    std::istringstream lines(out);
    std::string line;
    while (std::getline(lines, line)) {
        auto t1 = line.find('\t');
        if (t1 == std::string::npos) continue;
        auto t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos) continue;
        std::string name = line.substr(0, t1);
        std::string image = line.substr(t1 + 1, t2 - t1 - 1);
        std::string ports = line.substr(t2 + 1);

        auto it = std::sregex_iterator(ports.begin(), ports.end(), host_port_re);
        for (auto end_it = std::sregex_iterator(); it != end_it; ++it) {
            int port = 0;
            try {
                port = std::stoi((*it)[1].str());
            } catch (...) {
                continue;
            }
            if (port < start || port > end) continue;
            if (result.count(port)) continue;
            PortInfo info;
            info.port = port;
            info.is_docker = true;
            info.container = name;
            info.image = image;
            result[port] = std::move(info);
        }
    }
    return result;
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

            // Detección de pm2: sus procesos gestionados llevan pm_id/name en el
            // entorno. Nos deja operar vía `pm2` en vez de kill/relaunch crudos
            // (matar a secas no sirve: pm2 lo revive).
            auto env = read_environ(pid);
            if (env.count("pm_id")) {
                info.is_pm2 = true;
                auto n = env.find("name");
                info.pm2_name = (n != env.end() && !n->second.empty())
                                    ? n->second
                                    : env["pm_id"];
            }
        }
        if (info.cmd.empty()) info.cmd = info.app;

        result[port] = std::move(info);
    }

    // Complementa con contenedores docker. Esto (a) atribuye nombre+imagen a los
    // puertos que ss vio como docker-proxy/dockerd, y (b) añade puertos docker
    // que ss no vio (userland-proxy off, rootless).
    for (auto& [port, dinfo] : scan_docker(start, end)) {
        auto it = result.find(port);
        if (it == result.end()) {
            result[port] = std::move(dinfo);
        } else if (!it->second.is_docker) {
            it->second.is_docker = true;
            it->second.container = dinfo.container;
            it->second.image = dinfo.image;
        }
    }

    return result;
}

}  // namespace pm
