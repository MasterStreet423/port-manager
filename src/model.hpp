#pragma once

#include <cstdint>
#include <string>

namespace pm {

// Estado de un puerto respecto a lo que teníamos cacheado.
enum class State {
    Active,   // hay un proceso escuchando y coincide con la caché
    New,      // apareció un proceso que no estaba cacheado
    Dead,     // estaba cacheado pero ya no hay nadie escuchando
    Replaced, // ahora escucha un proceso DISTINTO al cacheado
};

// Datos de un proceso escuchando en un puerto (o del último conocido).
struct PortInfo {
    int port = 0;
    int pid = 0;
    std::string app;        // nombre corto del proceso (comm)
    std::string cmd;        // línea de comando completa (args)
    std::string cwd;        // directorio de trabajo
    bool is_docker = false;
    std::string container;  // nombre del contenedor docker
    std::string image;      // imagen del contenedor docker
    bool is_pm2 = false;
    std::string pm2_name;   // nombre de la app en pm2

    // Firma usada para decidir si "es el mismo servicio" o fue reemplazado.
    std::string signature() const {
        if (is_docker) return "docker:" + image;
        if (is_pm2) return "pm2:" + pm2_name;
        return cmd;
    }

    bool has_process() const { return pid > 0 || is_docker || is_pm2; }
};

// Entrada persistida en la caché, con estado e historial.
struct CacheEntry {
    PortInfo info;                 // último proceso conocido (canónico)
    State state = State::New;
    std::int64_t first_seen = 0;   // epoch segundos
    std::int64_t last_seen = 0;    // epoch segundos

    // Cuando detectamos un reemplazo dejamos aquí al proceso entrante
    // hasta que el usuario confirme.
    bool pending_replacement = false;
    bool replacement_dismissed = false;
    PortInfo incoming;
};

inline const char* state_label(State s) {
    switch (s) {
        case State::Active:   return "ACTIVO";
        case State::New:      return "NUEVO";
        case State::Dead:     return "MUERTO";
        case State::Replaced: return "REEMPLAZADO";
    }
    return "?";
}

}  // namespace pm
