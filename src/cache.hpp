#pragma once

#include <map>
#include <string>
#include <vector>

#include "model.hpp"

namespace pm {

struct Config {
    int start_port = 3000;
    int end_port = 3010;
};

// Mantiene el histórico de puertos en disco y calcula los estados
// (activo / muerto / reemplazado) al comparar con un nuevo escaneo.
class Cache {
public:
    Cache();

    const Config& config() const { return config_; }
    void set_range(int start, int end);

    // Reescanea el rango configurado y actualiza estados. Devuelve true si
    // se detectó al menos un reemplazo pendiente de confirmar.
    bool refresh();

    // Entradas a mostrar, ordenadas por puerto.
    std::vector<CacheEntry> entries() const;

    // Primer reemplazo pendiente de confirmar (o nullptr).
    const CacheEntry* pending_replacement() const;

    // Resuelve un reemplazo: aceptar adopta el proceso entrante como canónico.
    void resolve_replacement(int port, bool accept);

    // Elimina una entrada de la caché (p.ej. tras matar algo que ya no importa).
    void forget(int port);

    void save() const;

private:
    void load();
    std::string path() const;

    Config config_;
    std::map<int, CacheEntry> entries_;
};

}  // namespace pm
