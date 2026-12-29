# Clot

Un escritorio Wayland en Blood, todavia en pañales. Usa `labwc` como compositor.

- `main.blood`: barra y arranque. `launcher.blood`: lanzador. `fondo.blood`: fondo.
- `bar.c`: Wayland, cairo/pango y teclado.
- `sesion/`: configuracion de labwc y la entrada para la pantalla de login.

## Compilar

    export PATH="$HOME/.blood/bin:$PATH"
    blood test
    blood build clot.main -o clot

## Probar dentro de otra sesion

`./clot`, `./clot launcher`, `./clot fondo`.

## Instalar la sesion (como root)

    ./instalar.sh          # instala labwc y Clot
    ./instalar.sh quitar

## Atajos en la sesion Clot

| Atajo | Accion |
|---|---|
| Super+Espacio | lanzador |
| Super+Enter | terminal |
| Super+Q | cerrar ventana |
| Super+Shift+E | salir de la sesion |

Las rutas de `c_flags` en `package.blood` salieron de `pkg-config` en esta maquina.
