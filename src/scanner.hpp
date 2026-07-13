#pragma once

#include <map>
#include <string>

#include "model.hpp"

namespace pm {

// Escanea los puertos [start, end] (inclusive) y devuelve la información de
// cada puerto que tenga un proceso escuchando, indexado por número de puerto.
std::map<int, PortInfo> scan_ports(int start, int end);

}  // namespace pm
