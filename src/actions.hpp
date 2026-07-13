#pragma once

#include <string>

#include "model.hpp"

namespace pm {

// Envía SIGTERM al proceso (y SIGKILL si sigue vivo). Devuelve un mensaje
// legible con el resultado.
std::string kill_process(int pid);

// Relanza un servicio a partir de su comando y directorio cacheados.
// Lo hace en segundo plano (setsid) para que sobreviva al cierre de la TUI.
// Devuelve un mensaje legible con el resultado.
std::string launch_process(const PortInfo& info);

}  // namespace pm
