#pragma once

#include <string>

#include "model.hpp"

namespace pm {

// Envía SIGTERM al proceso (y SIGKILL si sigue vivo). Devuelve un mensaje
// legible con el resultado.
std::string kill_process(int pid);

// Detiene un contenedor docker por su nombre (docker stop). Se usa en vez de
// kill_process para puertos docker, donde el PID sería el de docker-proxy y
// matarlo no detendría el contenedor. Devuelve un mensaje legible.
std::string stop_container(const std::string& container);

// Detiene una app gestionada por pm2 (pm2 stop). Se usa en vez de kill_process
// porque pm2 relanzaría el proceso si solo se le manda SIGTERM. Mensaje legible.
std::string pm2_stop(const std::string& name);

// Relanza un servicio a partir de su comando y directorio cacheados.
// Lo hace en segundo plano (setsid) para que sobreviva al cierre de la TUI.
// Devuelve un mensaje legible con el resultado.
std::string launch_process(const PortInfo& info);

}  // namespace pm
