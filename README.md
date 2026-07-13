# Port Manager

TUI en C++ para inspeccionar qué procesos escuchan en un rango de puertos,
matarlos y relanzarlos — con una **caché de puertos** que recuerda lo que hubo
antes.

Es la evolución del script original `puertos.sh`: mismo objetivo (ver puertos,
proyectos y contenedores docker) pero interactivo y con memoria.

## Qué hace de nuevo

- **Menú de configuración** del rango: puerto inicio y fin (ambos incluidos),
  persistido entre ejecuciones.
- **Caché de puertos**: si un servicio que estaba escuchando muere, sigue
  apareciendo marcado como `MUERTO` (con su último comando y ubicación).
- **Detección de reemplazos**: si matas un servicio y levantas *otro distinto*
  en el mismo puerto, te avisa —"antes era X, ahora es Y, ¿lo adopto?"— y tú
  decides (`Aceptar` / `Rechazar`).
- **Matar** el proceso seleccionado (SIGTERM y, si no cede, SIGKILL).
- **Relanzar** un servicio muerto usando el comando y directorio cacheados.
- **Docker**: reconoce contenedores (nombre + imagen) de forma robusta —también
  con `userland-proxy: false` o rootless— y usa `docker stop` / `docker start`
  al matar/relanzar (matar el `docker-proxy` no detendría el contenedor).
- **pm2**: detecta procesos gestionados por pm2 y usa `pm2 stop` / `pm2 start`
  en vez de `kill`, porque pm2 revive un proceso al que solo se le manda
  SIGTERM.

## Compilar

Requiere CMake ≥ 3.16, un compilador C++17 y acceso a internet la primera vez
(descarga FTXUI y nlohmann/json).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Usar

```bash
./build/port-manager          # sin sudo ve tus procesos
sudo ./build/port-manager     # con sudo ve todos (cwd/cmd de otros usuarios)
```

Teclas:

| Tecla   | Acción                                    |
|---------|-------------------------------------------|
| `↑` `↓` (o `j`/`k`) | navegar la lista               |
| `x` / `Supr` | matar el proceso seleccionado        |
| `l`     | relanzar el servicio (si está muerto)     |
| `r`     | reescanear ahora                          |
| `c`     | configurar el rango de puertos            |
| `q` / `Esc` | salir                                 |

## Dónde guarda el estado

`~/.local/state/port-manager/ports.json` (respeta `XDG_STATE_HOME`). Contiene el
rango configurado y el histórico de puertos. Bórralo para empezar de cero.

## Detalles de implementación

- `src/scanner.*` — una sola llamada a `ss -Htnlp`, enriquecida leyendo
  `/proc/<pid>/{comm,cmdline,cwd,environ}`; docker vía una sola `docker ps`
  (parseando la columna `Ports`); pm2 vía `pm_id`/`name` en `/proc/<pid>/environ`.
- `src/cache.*` — persistencia JSON y la máquina de estados
  `ACTIVO / NUEVO / MUERTO / REEMPLAZADO`.
- `src/actions.*` — matar/detener (`kill(2)`, `docker stop`, `pm2 stop`) y
  relanzar (`setsid` en el cwd guardado, `docker start`, `pm2 start`).
- `src/main.cpp` — la TUI con FTXUI.

### Limitaciones

- Docker en modo `--network host` se ve como un proceso normal (no publica con
  `-p`, así que no aparece como docker); matarlo con SIGTERM sí detiene su
  proceso.
- `docker start` / `pm2 start` requieren que el contenedor/app sigan existiendo
  (detenidos, no eliminados).
- Para ver el `cmd`/`cwd`/`environ` de procesos de otros usuarios necesitas
  `sudo`.
