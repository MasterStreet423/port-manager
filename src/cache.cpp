#include "cache.hpp"

#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>

#include <json.hpp>

#include "scanner.hpp"

using nlohmann::json;
namespace fs = std::filesystem;

namespace pm {
namespace {

std::int64_t now() { return static_cast<std::int64_t>(std::time(nullptr)); }

json to_json(const PortInfo& p) {
    return json{
        {"port", p.port},         {"pid", p.pid},
        {"app", p.app},           {"cmd", p.cmd},
        {"cwd", p.cwd},           {"is_docker", p.is_docker},
        {"container", p.container}, {"image", p.image},
        {"is_pm2", p.is_pm2},       {"pm2_name", p.pm2_name},
    };
}

PortInfo port_from_json(const json& j) {
    PortInfo p;
    p.port = j.value("port", 0);
    p.pid = j.value("pid", 0);
    p.app = j.value("app", "");
    p.cmd = j.value("cmd", "");
    p.cwd = j.value("cwd", "");
    p.is_docker = j.value("is_docker", false);
    p.container = j.value("container", "");
    p.image = j.value("image", "");
    p.is_pm2 = j.value("is_pm2", false);
    p.pm2_name = j.value("pm2_name", "");
    return p;
}

}  // namespace

Cache::Cache() { load(); }

std::string Cache::path() const {
    const char* xdg = std::getenv("XDG_STATE_HOME");
    fs::path base = xdg && *xdg ? fs::path(xdg)
                                : fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".") /
                                      ".local" / "state";
    return (base / "port-manager" / "ports.json").string();
}

void Cache::load() {
    std::ifstream f(path());
    if (!f) return;
    json j;
    try {
        f >> j;
    } catch (...) {
        return;
    }
    if (j.contains("config")) {
        config_.start_port = j["config"].value("start_port", config_.start_port);
        config_.end_port = j["config"].value("end_port", config_.end_port);
    }
    for (const auto& je : j.value("entries", json::array())) {
        CacheEntry e;
        e.info = port_from_json(je.value("info", json::object()));
        e.state = static_cast<State>(je.value("state", 0));
        e.first_seen = je.value("first_seen", now());
        e.last_seen = je.value("last_seen", now());
        e.replacement_dismissed = je.value("replacement_dismissed", false);
        entries_[e.info.port] = std::move(e);
    }
}

void Cache::save() const {
    json j;
    j["config"] = {{"start_port", config_.start_port}, {"end_port", config_.end_port}};
    json arr = json::array();
    for (const auto& [port, e] : entries_) {
        arr.push_back(json{
            {"info", to_json(e.info)},
            {"state", static_cast<int>(e.state)},
            {"first_seen", e.first_seen},
            {"last_seen", e.last_seen},
            {"replacement_dismissed", e.replacement_dismissed},
        });
    }
    j["entries"] = arr;

    fs::path p(path());
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p);
    if (f) f << j.dump(2);
}

void Cache::set_range(int start, int end) {
    config_.start_port = start;
    config_.end_port = end;
    save();
}

bool Cache::refresh() {
    auto scan = scan_ports(config_.start_port, config_.end_port);
    bool has_pending = false;

    // 1) Recorremos lo que está vivo ahora mismo.
    for (auto& [port, info] : scan) {
        auto it = entries_.find(port);
        if (it == entries_.end()) {
            CacheEntry e;
            e.info = info;
            e.state = State::New;
            e.first_seen = e.last_seen = now();
            entries_[port] = std::move(e);
            continue;
        }

        CacheEntry& e = it->second;
        e.last_seen = now();

        if (e.info.signature() == info.signature()) {
            // Mismo servicio (quizá reiniciado): refrescamos pid/datos.
            e.info = info;
            e.state = State::Active;
            e.pending_replacement = false;
            e.incoming = PortInfo{};
        } else {
            // Proceso distinto en el mismo puerto -> reemplazo.
            e.incoming = info;
            e.state = State::Replaced;
            if (!e.replacement_dismissed) {
                e.pending_replacement = true;
                has_pending = true;
            }
        }
    }

    // 2) Lo que estaba cacheado pero ya no aparece: muerto.
    for (auto& [port, e] : entries_) {
        if (port < config_.start_port || port > config_.end_port) continue;
        if (scan.count(port)) continue;
        e.state = State::Dead;
        e.pending_replacement = false;
        e.incoming = PortInfo{};
    }

    save();
    return has_pending;
}

std::vector<CacheEntry> Cache::entries() const {
    std::vector<CacheEntry> out;
    for (const auto& [port, e] : entries_) {
        if (port < config_.start_port || port > config_.end_port) continue;
        out.push_back(e);
    }
    return out;  // std::map ya está ordenado por puerto
}

const CacheEntry* Cache::pending_replacement() const {
    for (const auto& [port, e] : entries_)
        if (e.pending_replacement) return &e;
    return nullptr;
}

void Cache::resolve_replacement(int port, bool accept) {
    auto it = entries_.find(port);
    if (it == entries_.end()) return;
    CacheEntry& e = it->second;
    if (accept) {
        // Adoptamos el proceso entrante como el nuevo canónico.
        e.info = e.incoming;
        e.state = State::Active;
        e.first_seen = now();
        e.replacement_dismissed = false;
    } else {
        // No lo adoptamos: seguimos mostrándolo como reemplazado pero
        // no volvemos a preguntar automáticamente.
        e.replacement_dismissed = true;
    }
    e.pending_replacement = false;
    e.incoming = PortInfo{};
    save();
}

void Cache::forget(int port) {
    entries_.erase(port);
    save();
}

}  // namespace pm
