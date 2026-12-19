# Cutefish Compositor

The Cutefish Wayland compositor, with window management, the desktop shell,
the lock screen and Xwayland in one process. Its Wayland server and window
management are designed after Chromium's Exo and Ash.

<img src="screenshots/desktop.jpg" alt="Cutefish desktop" width="1080">

## Dependencies

cutefish-toolkit, the cutefish-framework clients and libwayland 1.23 or newer.
At runtime it needs `adwaita-icon-theme` and `xwayland`. Tests also need
`libgtest-dev`.

## Build

```bash
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX:PATH=/usr ..
make
sudo make install
```

Pass `-DBUILD_TESTING=ON` to build the tests.

## Cursor troubleshooting

If the pointer disappears during video playback even after leaving the player,
set `SoftwareCursor=true` under `[Appearance]` in
`~/.config/cutefish/services.conf`. The compositor watches this file and
switches to drawing the cursor in the scene. Set it to `false` or remove
the key to restore hardware cursors. Players can still hide the pointer
while it is idle.

## Open-source references

Parts of the compositor were written with an open-source project as their
reference:

- `src/input/pointer_acceleration.cpp`: pointer acceleration curves,
  reimplemented from [IOHIDFamily](https://github.com/apple-oss-distributions/IOHIDFamily)
  (Apple Public Source License 2.0): `IOHIDParametricAcceleration`'s
  parametric curve. Its curve table is the `HIDAccelCurves` table of
  IOHIDFamily's generic HID pointer, converted from 16.16 fixed point, so
  the file is under the APSL 2.0; see [LICENSE.apsl](LICENSE.apsl).

## License

BSD-3-Clause; see [LICENSE](LICENSE). Files that follow Chromium's code keep
its notice in [LICENSE.chromium](LICENSE.chromium), code from sommelier
in [LICENSE.sommelier](LICENSE.sommelier), and
`src/input/pointer_acceleration.cpp` is under the APSL 2.0
([LICENSE.apsl](LICENSE.apsl)).

## Crystal Glass y Webtop/Selkies (este fork)

### Diagnóstico AMDGPU (.10)

La revisión `.10` deja desactivada por defecto la solicitud de estado de
rendimiento máximo de AMDGPU. El controlador administra las frecuencias y el
voltaje; Crystal Glass y la aceleración gráfica continúan activos. Para volver
al comportamiento anterior, inicia el compositor con `CUTEFISH_AMDGPU_BOOST=1`.
Al arrancar se registra si el override está desactivado.

Este cambio elimina una intervención opcional sobre el estado de energía de la
GPU. Es una mitigación de un posible desencadenante, no una confirmación de la
causa de los bloqueos: requiere comprobar sesiones largas en la RX 6600 XT.
Los tests de `amdgpu_boost_test` interceptan las llamadas DRM y verifican que el
camino por defecto no consulta ni crea contextos en el dispositivo.

Este fork integra los cambios de `webtop-cutefish-wayland` directamente en el
código, sobre la revisión upstream `489f5f3`. Conserva las mejoras posteriores a
`1c0a077`, incluidas las transiciones de ventanas y el renderer dividido en
`egl_renderer.cpp` y `egl_renderer_draw.cpp`. No hay que aplicar parches externos.

- Salida Wayland anidada con `RemoteDesktop`, EGL surfaceless, entrada, resolución
  dinámica y scroll de Selkies/Pixelflux.
- Crystal Glass nativo y **Crystal Glass Settings**, con el toolkit de Cutefish,
  D-Bus de sesión, perfiles, exclusiones y persistencia.
- Opción **Fondos grises y negros** con detección conservadora de uniformidad,
  regiones uniformes en bordes y protección de contornos, texto y vídeos YUV.
  Comparte la máscara GPU entre texturas RGB y EGLImage externas. No incluye
  la extensión de YouTube, su puente ni reconocimiento de texto.
- Portapapeles de Selkies autorizado sólo en modo Webtop (`CUTEFISH_WEBTOP=1`),
  para el lanzador Selkies del mismo usuario; la sesión nativa conserva su política.

### Ajustes

Abre **Crystal Glass Settings** desde el lanzador o ejecuta
`cutefish-crystal-glass-settings`. Los cambios se aplican al momento a las ventanas
existentes y futuras. Hay tres interruptores: efectos, material Crystal Glass y
fondos grises/negros. También hay perfiles Crystal/Soft/Prism, restauración y
exclusiones por application ID exacto.

| Control | Valor inicial |
| --- | ---: |
| Transparencia | 25 % |
| Blur | 25 % |
| Esquinas redondeadas | 45 % |
| Anchura del bisel | 55 % |
| Profundidad | 50 % |
| Refracción | 40 % |
| Aberración cromática | 5 % |
| Reflejos | 15 % |
| Iluminación de bordes | 75 % |
| Sombreado interior | 10 % |
| Saturación | 100 % |
| Tinte | 5 % |
| Sensibilidad de fondos | 35 % |
| Protección de textos y contornos | 100 % |
| Protección de imágenes e iconos | 100 % |
| Tolerancia de grises y negros | 35 % |
| Suavizado de límites | 50 % |

Se aplica a ventanas normales de Cutefish, Qt, GTK, Chromium y XWayland. Se excluyen
escritorio, dock, paneles, ventanas emergentes y pantalla completa. El blur nativo
del cliente se conserva por separado; no se utiliza Picom ni un compositor X11.
Cerrar y minimizar la aplicación de ajustes conserva la corrección de la cabecera.

La detección exige neutralidad, uniformidad local y muestras uniformes de color
coincidente en dos bordes distintos de la superficie. Los puntos de referencia
son fijos: el texto distante no proyecta bandas sobre el fondo. Las discontinuidades
locales protegen el contenido y los colores originales de los trazos.
Cuando el píxel coincide exactamente con un fondo uniforme confirmado en dos
bordes, la transparencia puede llegar hasta el contorno sin conservar un collar
opaco. Una comprobación de densidad a dos distancias protege el detalle de imágenes
antes de permitir esa excepción. Una ruta corta y continua hacia una zona uniforme
puede confirmar también el fondo entre controles cercanos. El suavizado no filtra
los colores del cliente.

En contornos neutros estrechos con extremos uniformes repetidos, se estima la
cobertura del trazo y se retira sólo la contribución del fondo ya mezclado en
el antialiasing. Los núcleos del trazo conservan su color; los valores RGBA de
borde cambian para componer esa misma cobertura sobre el fondo nuevo. La operación
es idéntica al original con atenuación cero. Se exige un único fondo confirmado,
mezcla coherente de RGB y alfa, espacio de fondo a ambos lados y protección de
textura de imagen. El contenido ambiguo se conserva. No se rasterizan fuentes ni
se reconstruyen glifos mediante OCR. El blur sigue leyendo sólo
el backdrop anterior a la ventana. No hay lecturas de framebuffer a CPU ni nuevas
pasadas o texturas auxiliares: la máscara se evalúa en el shader de composición,
con bucles acotados y salidas tempranas. La separación del antialiasing se evalúa
sólo en candidatos a contorno; las zonas planas y los colores protegidos la omiten.

Las regiones nativas de blur describen el filtro del backdrop; el protocolo
actual no aporta una máscara semántica que separe fondos y controles del búfer.
Por eso no convierten automáticamente los grises de su interior en fondos:
los botones, iconos y otros elementos opacos necesitan la misma protección de
contenido que el resto de la ventana. Los márgenes de sombra anunciados por el
cliente se excluyen de la búsqueda de colores de fondo.

La detección compara RGB desmultiplicado y uniformidad de alfa, incluidos fondos
nativos parcialmente transparentes. Sólo los fondos detectados escalan su RGB y
su alfa originales por el mismo factor, manteniendo el blending premultiplicado
(`ONE`, `ONE_MINUS_SRC_ALPHA`). Los contornos de alfa y el contenido protegido
conservan sus valores. La opacidad global del cliente y las animaciones mantienen
su comportamiento.

El respaldo de regiones se aproxima mediante tres puntos fijos por borde y sus
vecindarios uniformes; no equivale a una segmentación semántica. Una imagen plana integrada en RGB puede resultar
indistinguible de un fondo, y la protección conservadora puede dejar zonas de
fondo opacas cerca de texto o gráficos. Para contenido ambiguo se pueden reforzar
los controles o excluir su application ID. No se garantiza identificación perfecta
de imágenes a partir de un búfer aplanado. Los controles se guardan y aplican en
vivo; bajar las protecciones permite una detección más permisiva.

La configuración se guarda atómicamente en
`$XDG_CONFIG_HOME/cutefish/crystal-glass.json`, con fallback en
`~/.config/cutefish/crystal-glass.json`. Un archivo inexistente o inválido utiliza
los valores iniciales. La clave retirada `chromiumIntegration` se ignora al leer
perfiles antiguos, conservando el resto de sus valores.

El compositor publica `org.cutefish.CrystalGlass` en el bus de sesión, objeto
`/org/cutefish/CrystalGlass`: `GetSettings() → s`, `UpdateSettings(s) → b`,
`Reset() → b` y señal `SettingsChanged`. Los porcentajes se validan entre 0 y 100;
una actualización inválida se rechaza completa. Las claves son `transparency`,
`blur`, `rounding`, `bevel`, `depth`, `refraction`, `chroma`, `reflections`,
`edgeLight`, `innerShadow`, `saturation`, `tint`, `backgroundSensitivity`,
`textProtection`, `imageProtection`, `neutralTolerance`, `maskSmoothing`;
los booleanos son `enabled`,
`material`, `backgroundOnly`, y los IDs están en `excludedApplications`.

```bash
# Dentro del terminal de la sesión Cutefish:
gdbus call --session --dest org.cutefish.CrystalGlass \
  --object-path /org/cutefish/CrystalGlass \
  --method org.cutefish.CrystalGlass.UpdateSettings \
  '{"transparency":25,"blur":25,"backgroundOnly":true}'
```

### Dock en varias pantallas

En **Ajustes → Dock y escritorio → Mostrar el Dock en todas las pantallas**
puedes elegir entre un Dock por pantalla o uno solo. El interruptor requiere
el paquete complementario de Ajustes que genera `packaging/build-settings.sh`.
La preferencia se guarda en `shell.conf`, en la clave `AllScreens` de la sección
`[Dock]`, y está desactivada de forma predeterminada.

Con un único Dock en la parte inferior, lleva el puntero al borde inferior de
otra pantalla y muévelo rápidamente de lado a lado. También puedes tocar el
borde, subir unos 20 píxeles y volver a bajarlo en menos de 650 ms. Repite el
gesto para traer el Dock de vuelta. La pantalla principal del sistema se
mantiene y el Dock vuelve a ella si desconectas la pantalla de destino.

### Imagen Webtop y paquetes Debian

`Dockerfile.webtop` construye la imagen por etapas desde
`ghcr.io/linuxserver/baseimage-selkies:debiantrixie`, fijada por digest. Compila
**este árbol local**, genera el DEB y lo instala con APT en la imagen final.
Mantiene s6, Selkies, Pixelflux, audio, aplicaciones proot y Wayland. Las herramientas
y cabeceras de desarrollo permanecen en la etapa builder. PipeWire y SPA se
resuelven con pkg-config; gettext compila las traducciones.

```bash
# Compilar la imagen:
docker build -f Dockerfile.webtop --build-arg BUILD_JOBS=4 \
  -t cutefish-fork-webtop:local .

# Exportar DEB a un directorio vacío:
docker build -f Dockerfile.webtop --target packages \
  --output type=local,dest=dist .
tools/verify-package.sh dist/cutefish-compositor_*.deb

# Sesión independiente con perfil persistente:
docker run -d --name cutefish-fork --shm-size=1g \
  -p 127.0.0.1:3002:3001 -v cutefish-fork-config:/config \
  -e SELKIES_ENABLE_BASIC_AUTH=false -e PASSWORD= \
  cutefish-fork-webtop:local
```

Abre `https://localhost:3002` y acepta el certificado local. La orden anterior
limita el acceso al propio host y no configura autenticación. Los datos se guardan
en el volumen `cutefish-fork-config`.

El paquete se llama `cutefish-compositor`, revisión `1.0-1+crystalglass.9`, e incluye
la aplicación, icono, lanzador, traducciones e interfaz D-Bus. `debian/README.fork`
documenta su procedencia. La siguiente guía genera un paquete instalable desde
el código fuente utilizando el directorio `debian/` del repositorio.

### Generar un .deb desde el código fuente

Con Docker y Buildx instalados, clona el repositorio y ejecuta desde su raíz:

```bash
git clone https://github.com/djmanri3/cutefish-compositor.git
cd cutefish-compositor
docker buildx build -f Dockerfile.webtop --target packages \
  --platform linux/amd64 --build-arg BUILD_JOBS=4 \
  --output type=local,dest=dist .
tools/verify-package.sh dist/cutefish-compositor_1.0-1+crystalglass.9_amd64.deb
```

El resultado es `dist/cutefish-compositor_1.0-1+crystalglass.9_amd64.deb`. La etapa
`packages` exporta el paquete sin arrancar el escritorio ni instalarlo en el host.
Para ARM64 cambia `linux/amd64` por `linux/arm64` y el sufijo del archivo por
`arm64`; si tu CPU es de otra arquitectura, el builder debe tener QEMU/binfmt.

También puedes compilar directamente en **Debian Trixie**. Después de clonar el
repositorio y entrar en su directorio, instala las herramientas y configura el
repositorio Cutefish con la clave incluida, igual que hace el Dockerfile:

```bash
sudo apt-get update
sudo apt-get install -y build-essential dpkg-dev ca-certificates
sudo install -D -m 644 docker/cutefish.asc /etc/apt/keyrings/cutefish.asc
printf '%s\n' 'deb [signed-by=/etc/apt/keyrings/cutefish.asc] https://download.cutefish.org/debian trixie-nightly main' \
  | sudo tee /etc/apt/sources.list.d/cutefish.list
sudo apt-get update
# Lee las dependencias de compilación del debian/control local:
sudo apt-get build-dep -y .
dpkg-checkbuilddeps
DEB_BUILD_OPTIONS="parallel=4 nocheck" dpkg-buildpackage --build=binary --no-sign
```

`dpkg-buildpackage` compila y empaqueta; no necesitas ejecutar `sudo make install`.
La compilación se ejecuta como usuario normal y deja los `.deb` **en el directorio
padre del repositorio**, para la arquitectura nativa del equipo. La versión procede
de `debian/changelog`. Comprueba e instala el paquete con:

```bash
PACKAGE_ARCH=$(dpkg --print-architecture)
PACKAGE_VERSION=$(dpkg-parsechangelog -SVersion)
PACKAGE_DEB="../cutefish-compositor_${PACKAGE_VERSION}_${PACKAGE_ARCH}.deb"
tools/verify-package.sh "$PACKAGE_DEB"
dpkg-deb --contents "$PACKAGE_DEB"
sudo apt install "$PACKAGE_DEB"
```

El DEB principal incluye Crystal Glass Settings; un eventual paquete `-dbgsym`
contiene símbolos de depuración y no es necesario para usarlo. `nocheck` omite las
pruebas durante el empaquetado; consulta la sección de pruebas para ejecutarlas
por separado. En Docker las herramientas quedan en la etapa builder; en una
compilación directa se instalan en el sistema donde ejecutas estos comandos.

La compilación es nativa para la arquitectura de la etapa; no hay rutas de
bibliotecas amd64/arm64 codificadas. Para construir ambas plataformas hace falta
un builder compatible o QEMU:

```bash
docker buildx build -f Dockerfile.webtop --platform linux/amd64,linux/arm64 \
  -t TU_REGISTRO/cutefish-fork-webtop:latest --push .
```

### Paquetes para amd64 y arm64

La [release v1.0-crystalglass.9](https://github.com/djmanri3/cutefish-compositor/releases/tag/v1.0-crystalglass.9)
publica los DEB por arquitectura. El DEB ARM64 también se conserva en `packages/`
en `main`, junto con su suma SHA-256 y procedencia. Selecciona la que devuelve
`dpkg --print-architecture` en el equipo de destino. Para reproducir la
compilación ARM64 desde un host amd64 con QEMU/binfmt habilitado:

```bash
docker buildx build -f Dockerfile.webtop --platform linux/arm64 \
  --target packages --build-arg BUILD_JOBS=6 \
  --output type=local,dest=dist .
tools/verify-package.sh dist/cutefish-compositor_1.0-1+crystalglass.9_arm64.deb
dpkg-deb -f dist/cutefish-compositor_1.0-1+crystalglass.9_arm64.deb Architecture
# Debe devolver arm64.
```

Para amd64 utiliza `--platform linux/amd64`. Los dos archivos tienen nombres
distintos y pueden exportarse al mismo directorio. La compilación bajo QEMU
puede tardar más que en una máquina ARM64 nativa. Instala el paquete de tu
arquitectura con `sudo apt install ./cutefish-compositor_1.0-1+crystalglass.9_arm64.deb`
(sustituye `arm64` por `amd64` cuando corresponda), con el repositorio Cutefish
de Debian Trixie configurado para resolver sus dependencias.

### Pruebas de esta integración

`crystal-glass/tests.cpp` verifica política de ventanas, alfa, daño y píxeles EGL
surfaceless, incluidos RGB importado y YUV. Se compila con
`-DCRYSTAL_GLASS_TESTS=ON`; no requiere habilitar toda la suite upstream.
`tests/crystal-glass-dbus.py` verifica validación, persistencia y perfiles antiguos.
Ejecuta esta prueba con HOME, XDG_CONFIG_HOME, XDG_RUNTIME_DIR y bus privados,
nunca sobre el bus del escritorio habitual:

```bash
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr \
  -DCMAKE_BUILD_TYPE=Release -DCRYSTAL_GLASS_TESTS=ON
cmake --build build --target crystal-glass-tests --parallel 4
TASK_TEST_HOME="$(mktemp -d)"
mkdir -p "$TASK_TEST_HOME/config" "$TASK_TEST_HOME/runtime"
chmod 700 "$TASK_TEST_HOME/runtime"
HOME="$TASK_TEST_HOME" XDG_CONFIG_HOME="$TASK_TEST_HOME/config" \
  XDG_RUNTIME_DIR="$TASK_TEST_HOME/runtime" LIBGL_ALWAYS_SOFTWARE=1 \
  dbus-run-session -- python3 tests/crystal-glass-dbus.py \
  "$PWD/build/crystal-glass/crystal-glass-tests"
rm -rf "$TASK_TEST_HOME"
# La misma prueba aislada tiene un lanzador preparado:
tools/test-crystal-glass.sh build
python3 tests/remote-scroll-events.py
```

`tests/webtop-clipboard-integration.py` comprueba el portapapeles en una instancia
Webtop de prueba: ejecútalo como `abc`, con `/lsiopy/bin/python3` y el entorno de
la sesión Wayland. No se debe ejecutar sobre una sesión de usuario en uso. La
suite upstream y su aislamiento original en `tests/isolate.py` se conservan.

Validación local en **linux/amd64**: compilación completa, generación e instalación
del DEB `.9`, recursos/dependencias verificados, imagen final `healthy` sin
GCC/G++/Make/CMake/Ninja, pruebas Crystal Glass/D-Bus/EGL y scroll, y 148 pruebas
upstream seleccionadas de opciones, teclado, escena, animaciones, daño, captura,
cross-fade y portapapeles. En el contenedor final se han comprobado la aplicación
nativa, los cambios en caliente, exclusiones y persistencia, clics reales en
minimizar/cerrar, Chromium Wayland y pegado desde Selkies con Unicode y múltiples
líneas. Las pruebas gráficas usaron contenedores desechables independientes.

Validación adicional en **linux/arm64 bajo QEMU**: compilación completa del DEB
`.9`, metadatos `Architecture: arm64` y ejecutables ELF AArch64 comprobados,
recursos/dependencias verificados, instalación correcta con `dpkg`, comprobación
APT sin dependencias pendientes, bibliotecas dinámicas resueltas y arranque de
`cutefish-compositor --help`. También pasan las pruebas Crystal Glass de
configuración, política de ventanas, daño, subsuperficies y píxeles EGL con
llvmpipe, así como D-Bus, persistencia, restauración y scroll. Esta validación
se ha ejecutado por emulación; no incluye una sesión gráfica interactiva ni
pruebas en hardware ARM físico.

La prueba gráfica de ajustes está en `tests/webtop-crystal-settings.py`; requiere
un contenedor de prueba a 1600 × 1000, el usuario `abc` y `/lsiopy/bin/python3`.
Obtiene automáticamente el bus y el socket Wayland de su compositor. Para fijar
esa resolución al crear el contenedor de prueba, utiliza
`SELKIES_MANUAL_RESOLUTION=true`, `SELKIES_MANUAL_WIDTH=1600` y
`SELKIES_MANUAL_HEIGHT=1000`. Cambia sólo los ajustes de esa sesión de prueba y
restaura sus valores al acabar.
