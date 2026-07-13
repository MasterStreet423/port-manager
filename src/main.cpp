#include <functional>
#include <string>
#include <vector>

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include "actions.hpp"
#include "cache.hpp"
#include "model.hpp"

using namespace ftxui;
using namespace pm;

namespace {

Color state_color(State s) {
    switch (s) {
        case State::Active:   return Color::Green;
        case State::New:      return Color::GreenLight;
        case State::Dead:     return Color::RedLight;
        case State::Replaced: return Color::Yellow;
    }
    return Color::White;
}

std::string display_app(const CacheEntry& e) {
    if (e.info.is_docker) return "🐳 " + e.info.container;
    if (e.info.is_pm2) return "⚡ " + e.info.pm2_name;
    return e.info.app;
}

std::string detail_line(const PortInfo& p) {
    if (p.is_docker) return "[📦 " + p.image + "]";
    std::string d;
    if (!p.cwd.empty()) {
        auto slash = p.cwd.find_last_of('/');
        std::string base = slash == std::string::npos ? p.cwd : p.cwd.substr(slash + 1);
        d = "[📁 " + base + "] ";
    }
    return d + p.cmd;
}

}  // namespace

int main() {
    Cache cache;
    cache.refresh();

    auto screen = ScreenInteractive::Fullscreen();

    std::vector<CacheEntry> rows = cache.entries();
    int selected = 0;

    // Modales.
    bool show_config = false, show_kill = false, show_launch = false;
    bool show_msg = false, show_replace = false;
    std::string message;
    int replace_port = -1;

    auto clamp_sel = [&] {
        if (rows.empty()) { selected = 0; return; }
        if (selected < 0) selected = 0;
        if (selected >= (int)rows.size()) selected = (int)rows.size() - 1;
    };

    std::function<void()> do_refresh = [&] {
        bool pending = cache.refresh();
        rows = cache.entries();
        clamp_sel();
        if (pending) {
            if (const CacheEntry* p = cache.pending_replacement()) {
                replace_port = p->info.port;
                show_replace = true;
            }
        }
    };

    auto find_entry = [&](int port) -> const CacheEntry* {
        for (const auto& e : rows)
            if (e.info.port == port) return &e;
        return nullptr;
    };

    // ---- Vista principal (tabla) ----
    auto render_main = [&]() -> Element {
        Elements list;
        auto header = hbox({
            text(" PUERTO ") | size(WIDTH, EQUAL, 8),
            separator(),
            text(" ESTADO ") | size(WIDTH, EQUAL, 13),
            separator(),
            text(" APP / CONTENEDOR ") | size(WIDTH, EQUAL, 24),
            separator(),
            text(" PID ") | size(WIDTH, EQUAL, 8),
            separator(),
            text(" PROYECTO / IMAGEN Y COMANDO "),
        }) | bold | color(Color::Cyan);
        list.push_back(header);
        list.push_back(separator());

        if (rows.empty()) {
            list.push_back(text("  (sin puertos en el rango; pulsa 'c' para configurar) ") |
                           dim | center);
        }

        for (int i = 0; i < (int)rows.size(); ++i) {
            const CacheEntry& e = rows[i];
            Color c = state_color(e.state);
            std::string pid = e.info.pid > 0 ? std::to_string(e.info.pid) : "-";

            Element row = hbox({
                text(" " + std::to_string(e.info.port) + " ") | size(WIDTH, EQUAL, 8),
                separator(),
                text(" " + std::string(state_label(e.state)) + " ") | color(c) |
                    size(WIDTH, EQUAL, 13),
                separator(),
                text(" " + display_app(e) + " ") | size(WIDTH, EQUAL, 24),
                separator(),
                text(" " + pid + " ") | size(WIDTH, EQUAL, 8),
                separator(),
                text(" " + detail_line(e.info)) | dim | flex,
            });
            if (i == selected) row = row | inverted;
            list.push_back(row);
        }

        Element table = vbox(std::move(list)) | flex;

        // Panel de detalle del elemento seleccionado.
        Elements detail;
        if (!rows.empty() && selected < (int)rows.size()) {
            const CacheEntry& e = rows[selected];
            detail.push_back(hbox({text("Puerto: ") | bold,
                                   text(std::to_string(e.info.port)),
                                   text("   Estado: ") | bold,
                                   text(state_label(e.state)) | color(state_color(e.state)),
                                   text("   PID: ") | bold,
                                   text(e.info.pid > 0 ? std::to_string(e.info.pid) : "-")}));
            if (!e.info.cwd.empty())
                detail.push_back(hbox({text("Ubicación: ") | bold, paragraph(e.info.cwd)}));
            detail.push_back(hbox({text("Comando:   ") | bold,
                                   paragraph(e.info.cmd.empty() ? "(desconocido)" : e.info.cmd)}));
            if (e.state == State::Replaced && e.info.signature() != e.incoming.signature() &&
                e.incoming.has_process()) {
                detail.push_back(separator());
                detail.push_back(text("Ahora escucha en su lugar:") | color(Color::Yellow));
                detail.push_back(paragraph(detail_line(e.incoming)));
            }
            if (e.state == State::Dead)
                detail.push_back(text("Está muerto — pulsa 'l' para relanzarlo.") |
                                 color(Color::RedLight));
        }

        auto footer = hbox({
            text(" ↑/↓ ") | inverted, text(" navegar   "),
            text(" x ") | inverted, text(" matar   "),
            text(" l ") | inverted, text(" lanzar   "),
            text(" r ") | inverted, text(" reescanear   "),
            text(" c ") | inverted, text(" config   "),
            text(" q ") | inverted, text(" salir "),
        });

        return vbox({
                   text(" Port Manager ") | bold | center | bgcolor(Color::Blue),
                   table,
                   vbox(std::move(detail)) | border | size(HEIGHT, LESS_THAN, 8),
                   footer,
               }) |
               flex;
    };

    // ---- Modal: configuración ----
    std::string start_str = std::to_string(cache.config().start_port);
    std::string end_str = std::to_string(cache.config().end_port);
    auto input_start = Input(&start_str, "inicio");
    auto input_end = Input(&end_str, "fin");
    auto config_save = Button("Guardar", [&] {
        try {
            int s = std::stoi(start_str);
            int en = std::stoi(end_str);
            if (s > 0 && en >= s && en <= 65535) {
                cache.set_range(s, en);
                do_refresh();
                selected = 0;
                show_config = false;
            } else {
                message = "Rango inválido. Usa 1..65535 con inicio ≤ fin.";
                show_msg = true;
            }
        } catch (...) {
            message = "Los puertos deben ser números.";
            show_msg = true;
        }
    });
    auto config_cancel = Button("Cancelar", [&] { show_config = false; });
    auto config_container =
        Container::Vertical({input_start, input_end,
                             Container::Horizontal({config_save, config_cancel})});
    auto config_dialog = Renderer(config_container, [&] {
        return vbox({
                   text("Configuración de rango de puertos") | bold | center,
                   separator(),
                   hbox({text("Puerto inicio: ") | size(WIDTH, EQUAL, 16),
                         input_start->Render() | border | size(WIDTH, EQUAL, 12)}),
                   hbox({text("Puerto fin:    ") | size(WIDTH, EQUAL, 16),
                         input_end->Render() | border | size(WIDTH, EQUAL, 12)}),
                   text("(ambos incluidos)") | dim | center,
                   separator(),
                   hbox({config_save->Render(), text("  "), config_cancel->Render()}) | center,
               }) |
               border | bgcolor(Color::Black) | size(WIDTH, EQUAL, 46);
    });

    // ---- Modal: confirmar kill ----
    auto kill_yes = Button("Sí", [&] {
        show_kill = false;
        if (!rows.empty() && selected < (int)rows.size()) {
            const PortInfo& info = rows[selected].info;
            message = info.is_docker ? stop_container(info.container)
                      : info.is_pm2  ? pm2_stop(info.pm2_name)
                                     : kill_process(info.pid);
            do_refresh();
            show_msg = true;
        }
    });
    auto kill_no = Button("Cancelar", [&] { show_kill = false; });
    auto kill_container = Container::Horizontal({kill_yes, kill_no});
    auto kill_dialog = Renderer(kill_container, [&] {
        bool has = !rows.empty() && selected < (int)rows.size();
        bool dock = has && rows[selected].info.is_docker;
        bool pm2 = has && rows[selected].info.is_pm2;
        std::string who = has ? display_app(rows[selected]) : "";
        std::string sub = dock  ? "docker stop"
                          : pm2 ? "pm2 stop"
                                : "PID " + std::to_string(has ? rows[selected].info.pid : 0);
        std::string title = dock  ? "¿Detener el contenedor?"
                            : pm2 ? "¿Detener la app pm2?"
                                  : "¿Matar el proceso?";
        return vbox({
                   text(title) | bold | center,
                   separator(),
                   text(who + "  (" + sub + ")") | center,
                   separator(),
                   hbox({kill_yes->Render(), text("  "), kill_no->Render()}) | center,
               }) |
               border | bgcolor(Color::Black) | size(WIDTH, EQUAL, 46);
    });

    // ---- Modal: confirmar lanzamiento ----
    auto launch_yes = Button("Sí, lanzar", [&] {
        show_launch = false;
        if (!rows.empty() && selected < (int)rows.size()) {
            message = launch_process(rows[selected].info);
            do_refresh();
            show_msg = true;
        }
    });
    auto launch_no = Button("Cancelar", [&] { show_launch = false; });
    auto launch_container = Container::Horizontal({launch_yes, launch_no});
    auto launch_dialog = Renderer(launch_container, [&] {
        const PortInfo blank;
        const PortInfo& p = rows.empty() ? blank : rows[selected].info;
        Elements body{text("¿Relanzar este servicio?") | bold | center, separator()};
        if (p.is_docker) {
            body.push_back(hbox({text("Contenedor: ") | bold, paragraph(p.container)}));
            body.push_back(hbox({text("Imagen:     ") | bold, paragraph(p.image)}));
            body.push_back(text("(docker start)") | dim | center);
        } else if (p.is_pm2) {
            body.push_back(hbox({text("App pm2: ") | bold, paragraph(p.pm2_name)}));
            body.push_back(text("(pm2 start)") | dim | center);
        } else {
            body.push_back(hbox({text("Comando: ") | bold, paragraph(p.cmd)}));
            body.push_back(hbox({text("En:      ") | bold, paragraph(p.cwd.empty() ? "." : p.cwd)}));
        }
        body.push_back(separator());
        body.push_back(hbox({launch_yes->Render(), text("  "), launch_no->Render()}) | center);
        return vbox(std::move(body)) | border | bgcolor(Color::Black) | size(WIDTH, EQUAL, 60);
    });

    // ---- Modal: reemplazo detectado ----
    auto replace_accept = Button("Aceptar", [&] {
        cache.resolve_replacement(replace_port, true);
        show_replace = false;
        do_refresh();
    });
    auto replace_reject = Button("Rechazar", [&] {
        cache.resolve_replacement(replace_port, false);
        show_replace = false;
        do_refresh();
    });
    auto replace_container = Container::Horizontal({replace_accept, replace_reject});
    auto replace_dialog = Renderer(replace_container, [&] {
        const CacheEntry* e = find_entry(replace_port);
        std::string oldn = e ? e->info.app : "?";
        std::string newn = "?";
        if (e) {
            const PortInfo& in = e->incoming;
            newn = in.is_docker ? in.container : in.is_pm2 ? in.pm2_name : in.app;
        }
        return vbox({
                   text("⚠  Cambio detectado en el puerto " + std::to_string(replace_port)) |
                       bold | color(Color::Yellow) | center,
                   separator(),
                   hbox({text("Antes: ") | bold, text(oldn)}),
                   hbox({text("Ahora: ") | bold, text(newn) | color(Color::Green)}),
                   text("¿Adoptar el nuevo proceso como el actual?") | center,
                   separator(),
                   hbox({replace_accept->Render(), text("  "), replace_reject->Render()}) | center,
               }) |
               border | bgcolor(Color::Black) | size(WIDTH, EQUAL, 56);
    });

    // ---- Modal: mensaje ----
    auto msg_ok = Button("OK", [&] { show_msg = false; });
    auto msg_dialog = Renderer(Container::Vertical({msg_ok}), [&] {
        return vbox({
                   paragraph(message),
                   separator(),
                   msg_ok->Render() | center,
               }) |
               border | bgcolor(Color::Black) | size(WIDTH, EQUAL, 56);
    });

    // ---- Composición ----
    auto base = Renderer([&] { return render_main(); });

    auto any_modal = [&] {
        return show_config || show_kill || show_launch || show_msg || show_replace;
    };

    auto app = base;
    app = app | Modal(config_dialog, &show_config);
    app = app | Modal(kill_dialog, &show_kill);
    app = app | Modal(launch_dialog, &show_launch);
    app = app | Modal(replace_dialog, &show_replace);
    app = app | Modal(msg_dialog, &show_msg);

    app = CatchEvent(app, [&](Event e) {
        if (any_modal()) return false;  // deja que el modal maneje sus teclas

        if (e == Event::Character("q") || e == Event::Escape) {
            screen.Exit();
            return true;
        }
        if (e == Event::ArrowDown || e == Event::Character("j")) {
            selected++;
            clamp_sel();
            return true;
        }
        if (e == Event::ArrowUp || e == Event::Character("k")) {
            // 'k' navega; para matar usamos la tecla de acción explícita abajo.
            selected--;
            clamp_sel();
            return true;
        }
        if (e == Event::Character("r")) {
            do_refresh();
            return true;
        }
        if (e == Event::Character("c")) {
            start_str = std::to_string(cache.config().start_port);
            end_str = std::to_string(cache.config().end_port);
            show_config = true;
            input_start->TakeFocus();
            return true;
        }
        if (e == Event::Character("x") || e == Event::Delete) {
            if (!rows.empty() &&
                (rows[selected].info.pid > 0 || rows[selected].info.is_docker ||
                 rows[selected].info.is_pm2))
                show_kill = true;
            return true;
        }
        if (e == Event::Character("l")) {
            if (!rows.empty()) {
                const PortInfo& info = rows[selected].info;
                bool ok = info.is_docker ? !info.container.empty()
                          : info.is_pm2  ? !info.pm2_name.empty()
                                         : !info.cmd.empty();
                if (ok) show_launch = true;
            }
            return true;
        }
        return false;
    });

    screen.Loop(app);
    return 0;
}
