![Quake Zero](misc/quakezero-banner.gif)

# Quake Zero

**by mijkeeee**

© 2026 by mijkeeee  
Разработка: 2026

Quake Zero es una implementación independiente y de código abierto de Quake Live (build 1069), basada en [ioquake3](https://ioquake3.org/) y mantenida por [Quake Club](https://quakeclub.com). Buscamos mejorar el rendimiento, el input y los gráficos en hardware moderno sin perder la compatibilidad con los servidores de Quake Live retail.

[Descargar](https://github.com/foressssst/quakezero/releases/latest) · [Todas las versiones](https://github.com/foressssst/quakezero/releases) · [Sitio web](https://quakeclub.com/quakezero) · [Discord](https://discord.gg/JKDWykm2Jy) · [English](#english)

## Descargar y jugar

Necesitas tener [Quake Live en Steam](https://store.steampowered.com/app/282440/Quake_Live/). Quake Zero es gratuito, pero no incluye los archivos originales del juego.

1. Descarga el instalador para Windows, Linux o macOS desde [Releases](https://github.com/foressssst/quakezero/releases). Descomprímelo si corresponde y abre el launcher.
2. Elige la carpeta de instalación. El launcher busca tu instalación de Quake Live y permite importar tus configs, HUDs y demos. Si no encuentra el juego, selecciona manualmente tu `pak00.pk3`.
3. Abre Quake Zero desde el launcher. Tu instalación de Steam no se modifica.

Utiliza la [versión estable](https://github.com/foressssst/quakezero/releases/latest) para jugar normalmente. Si quieres probar las previews, activa **Versiones experimentales** en las opciones del launcher. Los instaladores antiguos pueden conservar el nombre anterior del proyecto; el nuevo launcher permite migrar instalaciones existentes.

En Windows y Linux se utiliza Vulkan si es compatible, y OpenGL en caso contrario. En macOS, OpenGL es la opción predeterminada.

### macOS

El launcher aún no está notarizado por Apple, por lo que macOS puede indicar que está dañado. Si lo descargaste desde las releases oficiales y has comprobado que confías en la descarga, descomprime el archivo y ejecuta en Terminal:

```sh
xattr -dr com.apple.quarantine ~/Downloads/quakezero-launcher.app
```

Ajusta la ruta si es necesario y vuelve a abrir el launcher. Esto elimina la cuarentena únicamente de esa aplicación.

## Características

- Compatibilidad con los servidores retail de Quake Live y las configs existentes.
- OpenGL, OpenGL 2 y Vulkan, con NVIDIA Reflex y AMD Anti-Lag 2 en configuraciones Vulkan compatibles.
- FPS sin límite, soporte para mouse de alta frecuencia de sondeo y carga de recursos en varios hilos.
- Editor de HUD dentro del juego, ajustes de mira y más opciones gráficas y de sonido.
- Reproducción de demos, exportación de video, replay instantáneo y datos locales del modo streamer para overlays.
- Launcher con actualizaciones automáticas, navegador de servidores e integración con Quake Club.

Consulta las [notas de cada versión](https://github.com/foressssst/quakezero/releases) para conocer los cambios y la [lista de comandos](https://quakeclub.com/quakezero/commands) para ver las opciones de configuración.

## Compilaciones y seguridad

Las compilaciones oficiales del juego se generan mediante [GitHub Actions](https://github.com/foressssst/quakezero/actions). Para comprobar la procedencia de los instaladores que cuenten con una attestation, utiliza [GitHub CLI](https://cli.github.com/):

```sh
gh attestation verify quakezero-setup-windows-x64.exe -R foressssst/quakezero
```

Reemplaza el nombre por el del instalador que descargaste. Una attestation verifica la procedencia, no la ausencia de vulnerabilidades.

El launcher verifica las descargas mediante hashes SHA-256 y, desde las previews de la 4.0.0, la firma Ed25519 de los manifiestos de cada versión. El código fuente del juego y del [launcher](https://github.com/foressssst/quakezero-launcher) es público. Las versiones y actualizaciones utilizan GitHub y Cloudflare. Quake Club proporciona servicios integrados como servidores, partidas, perfiles, demos y noticias.

Descarga el juego desde las releases oficiales y revisa las advertencias del navegador, SmartScreen o antivirus antes de ejecutar un archivo. La firma del manifiesto y la de los ejecutables de Windows son protecciones distintas.

## Compilar y contribuir

Las instrucciones para Windows, Linux y macOS están en [BUILDING.md](BUILDING.md). Para reportar errores o proponer mejoras, utiliza [Issues](https://github.com/foressssst/quakezero/issues). Si necesitas ayuda con el juego, entra al [Discord](https://discord.gg/JKDWykm2Jy). Antes de enviar cambios, consulta [CONTRIBUTING.md](.github/CONTRIBUTING.md).

## Créditos y licencia

Quake Zero nació como un fork de [ioquakelive de Thomas Jones](https://github.com/tjone270/ioquakelive) y utiliza ioquake3 como base del motor. Su nombre hace referencia al anuncio original de Quake Live en QuakeCon 2007. Consulta [CREDITS.md](CREDITS.md) para conocer los colaboradores y proyectos de origen.
Este repositorio también incluye el [README original de ioquake3](docs/ioquake3-README.md).

El código del juego se distribuye bajo la [GNU GPL v2](COPYING.txt). Los componentes de terceros conservan sus licencias. Los archivos propietarios de Quake Live no se incluyen ni están cubiertos por esta licencia. Quake Zero no es una versión oficial de id Software ni de Bethesda.

## English

<details>
<summary>Read in English</summary>

An independent, open-source implementation of Quake Live (build 1069), based on [ioquake3](https://ioquake3.org/) and maintained by [Quake Club](https://quakeclub.com). The goal is to improve performance, input and rendering on modern hardware while preserving compatibility with retail Quake Live servers.

### Download and play

You need to own [Quake Live on Steam](https://store.steampowered.com/app/282440/Quake_Live/). Quake Zero is free but does not include the original game data.

1. Download the installer for Windows, Linux or macOS from [Releases](https://github.com/foressssst/quakezero/releases). Extract it if necessary and open the launcher.
2. Choose an installation folder. The launcher locates your Quake Live installation and can import your configs, HUDs and demos. If it cannot find the game, select your own `pak00.pk3` manually.
3. Start Quake Zero from the launcher. Your Steam installation is not modified.

Use the stable release for regular play. To try previews, enable **Experimental versions** in the launcher settings. Older releases may use the previous project name in their installer filenames; existing installations can be migrated by the new launcher.

On Windows and Linux, Vulkan is selected when supported, otherwise OpenGL is used. On macOS, OpenGL is the default.

#### macOS

The launcher is not yet notarized by Apple, so macOS may report that it is damaged. If you obtained it from the official releases and have verified that you trust the download, extract it and run the following command in Terminal:

```sh
xattr -dr com.apple.quarantine ~/Downloads/quakezero-launcher.app
```

Adjust the path if necessary, then open the launcher again. This removes quarantine only from that app.

### Features

- Compatibility with retail Quake Live servers and existing configs.
- OpenGL, OpenGL 2 and Vulkan, with NVIDIA Reflex and AMD Anti-Lag 2 on supported Vulkan configurations.
- Unlocked FPS, high-polling-rate mouse support and multithreaded asset loading.
- In-game HUD editor, crosshair settings and additional visual and audio options.
- Demo playback, video export, instant replay and local Streamer Mode data for overlays.
- Launcher with automatic updates, server browser and Quake Club integration.

See the [release notes](https://github.com/foressssst/quakezero/releases) for version-specific changes and the [command reference](https://quakeclub.com/quakezero/commands) for configuration options.

### Builds and security

Official game builds are produced using [GitHub Actions](https://github.com/foressssst/quakezero/actions). For installers with an artifact attestation, verify their origin with [GitHub CLI](https://cli.github.com/):

```sh
gh attestation verify quakezero-setup-windows-x64.exe -R foressssst/quakezero
```

Replace the filename with the installer you downloaded. An attestation verifies provenance, not the absence of vulnerabilities.

The launcher verifies downloads with SHA-256 hashes and, starting with the 4.0.0 previews, verifies Ed25519 signatures on release manifests. The source code for both the game and the [launcher](https://github.com/foressssst/quakezero-launcher) is public. Releases and updates use GitHub and Cloudflare. Quake Club provides integrated services such as servers, matches, profiles, demos and news.

Download from official releases and investigate browser, SmartScreen or antivirus warnings before running a file. Manifest signatures and Windows executable code signing are separate protections.

### Building and contributing

See [BUILDING.md](BUILDING.md) for Windows, Linux and macOS build instructions. For bugs and suggestions, use [Issues](https://github.com/foressssst/quakezero/issues). For help with the game, join [Discord](https://discord.gg/JKDWykm2Jy). Read [CONTRIBUTING.md](.github/CONTRIBUTING.md) before submitting changes.

### Credits and license

Quake Zero began as a fork of [Thomas Jones' ioquakelive](https://github.com/tjone270/ioquakelive) and uses ioquake3 as its engine foundation. The name refers to the original announcement of Quake Live at QuakeCon 2007. See [CREDITS.md](CREDITS.md) for contributors and upstream projects.
This repository also includes the [original ioquake3 README](docs/ioquake3-README.md).

The game code is licensed under the [GNU GPL v2](COPYING.txt). Third-party components retain their licenses. The proprietary Quake Live data is not included or covered by this license. Quake Zero is not an official id Software or Bethesda release.

</details>
