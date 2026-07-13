#include "actions.hpp"

#include <csignal>
#include <cstdlib>
#include <ctime>
#include <cerrno>
#include <cstring>

namespace pm {
namespace {

bool alive(int pid) { return ::kill(pid, 0) == 0 || errno != ESRCH; }

// Escapa una cadena para incrustarla entre comillas simples en /bin/sh.
std::string sh_quote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'')
            out += "'\\''";
        else
            out += c;
    }
    out += "'";
    return out;
}

}  // namespace

std::string kill_process(int pid) {
    if (pid <= 0) return "No hay un PID válido para matar.";

    if (::kill(pid, SIGTERM) != 0)
        return std::string("No se pudo enviar SIGTERM: ") + std::strerror(errno) +
               " (¿necesitas sudo?)";

    // Damos un momento a que termine limpio.
    struct timespec ts{0, 300 * 1000 * 1000};  // 300 ms
    ::nanosleep(&ts, nullptr);

    if (alive(pid)) {
        ::kill(pid, SIGKILL);
        return "Proceso " + std::to_string(pid) + " no respondió a SIGTERM; enviado SIGKILL.";
    }
    return "Proceso " + std::to_string(pid) + " terminado (SIGTERM).";
}

std::string launch_process(const PortInfo& info) {
    if (info.is_docker)
        return "Relanzar contenedores docker no está soportado (no guardamos el 'docker run').";
    if (info.cmd.empty())
        return "No hay comando guardado para relanzar este servicio.";

    std::string dir = info.cwd.empty() ? "." : info.cwd;
    // setsid + redirección para desligarlo por completo de la TUI.
    std::string full = "cd " + sh_quote(dir) + " && setsid " + info.cmd +
                       " >/dev/null 2>&1 < /dev/null &";

    int rc = std::system(full.c_str());
    if (rc != 0)
        return "El comando de lanzamiento devolvió código " + std::to_string(rc) + ".";
    return "Lanzado en segundo plano:\n  " + info.cmd + "\n  (en " + dir + ")";
}

}  // namespace pm
