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

std::string stop_container(const std::string& container) {
    if (container.empty()) return "No hay nombre de contenedor para detener.";
    std::string cmd = "docker stop " + sh_quote(container) + " >/dev/null 2>&1";
    int rc = std::system(cmd.c_str());
    if (rc != 0)
        return "docker stop devolvió código " + std::to_string(rc) +
               " (¿docker disponible? ¿permisos?).";
    return "Contenedor '" + container + "' detenido (docker stop).";
}

std::string pm2_stop(const std::string& name) {
    if (name.empty()) return "No hay nombre de app pm2 para detener.";
    std::string cmd = "pm2 stop " + sh_quote(name) + " >/dev/null 2>&1";
    int rc = std::system(cmd.c_str());
    if (rc != 0)
        return "pm2 stop devolvió código " + std::to_string(rc) + " (¿pm2 en PATH?).";
    return "App pm2 '" + name + "' detenida (pm2 stop).";
}

std::string launch_process(const PortInfo& info) {
    if (info.is_docker) {
        if (info.container.empty())
            return "No hay nombre de contenedor guardado para relanzar.";
        std::string cmd = "docker start " + sh_quote(info.container) + " >/dev/null 2>&1";
        int rc = std::system(cmd.c_str());
        if (rc != 0)
            return "docker start devolvió código " + std::to_string(rc) +
                   " (¿el contenedor todavía existe?).";
        return "Contenedor '" + info.container + "' iniciado (docker start).";
    }
    if (info.is_pm2) {
        if (info.pm2_name.empty())
            return "No hay nombre de app pm2 guardado para relanzar.";
        std::string cmd = "pm2 start " + sh_quote(info.pm2_name) + " >/dev/null 2>&1";
        int rc = std::system(cmd.c_str());
        if (rc != 0)
            return "pm2 start devolvió código " + std::to_string(rc) +
                   " (¿la app sigue en pm2?).";
        return "App pm2 '" + info.pm2_name + "' iniciada (pm2 start).";
    }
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
