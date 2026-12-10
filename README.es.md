# Driver de la Akiyama Pulsar para macOS

[English](README.md) · **Español**

<p align="center">
  <img src="docs/images/akiyama-pulsar.webp" alt="Controladora de DJ Akiyama Pulsar" width="400">
  <img src="docs/images/akiyama-pulsar-top.webp" alt="Akiyama Pulsar vista desde arriba" width="400">
</p>

**Hecho por [Hugo Alfaro](https://github.com/hugocomunica) con [ChatGPT (Codex)](https://openai.com/codex/).**

Un driver CoreAudio de código abierto para la **Akiyama Pulsar**, una controladora de DJ con tarjeta de sonido USB de 4 entradas y 4 salidas que macOS no reconoce como dispositivo de audio. Con el driver, Traktor y otros programas pueden sonar por sus salidas Master y de auriculares.

> **Solo para la Akiyama Pulsar.** Para comprobar la tuya, abre Información del Sistema > USB: el ID de fabricante debe ser `0x200c` y el de producto `0x1033`.

## Qué hace

- 4 entradas y 4 salidas, 16 bits, 48 kHz.
- Master y auriculares por salidas separadas, para preparar los temas en los cascos.
- Aparece como "Akiyama Pulsar" en Configuración de Audio MIDI y en los programas de audio.
- Solo usa la parte de audio de la Pulsar. Las partes MIDI y HID quedan para macOS y tu programa de DJ.
- Se ejecuta en espacio de usuario: sin extensiones del núcleo y sin cambiar los ajustes de seguridad del Mac.

## Estado: experimental

Es la primera versión pública, desarrollada y probada con una sola Pulsar. El paquete 0.1.0 sale del mismo código que se probó, con identificadores internos nuevos, pero este paquete exacto aún no se ha probado con la mesa. **Se agradece mucho que otros dueños cuenten cómo les va**.

| | Estado |
|---|---|
| Reproducción a 48 kHz | Funciona con Traktor en un Mac con chip de Apple, Master y auriculares |
| Chasquidos | Se notaron chasquidos ocasionales y la causa no está confirmada. En una prueba posterior de 90 segundos no se oyó ninguno |
| Sesiones largas | Sin comprobar. No confíes en él todavía para una actuación |
| Grabación (entradas) | Los canales están, pero no se ha comprobado la calidad |
| Volumen y silencio desde el Mac | Aparecen, pero no hacen nada. Usa los mandos de la mesa |
| Al desenchufar | "Akiyama Pulsar" sigue en la lista de dispositivos aunque la mesa no esté conectada |
| Macs con Intel | El driver se compila para Intel, pero nunca se ha probado en uno |
| Versiones de macOS | Compilado para macOS 12 o posterior, probado solo en la versión del Mac de desarrollo |
| 44,1 kHz | No compatible, la Pulsar solo ofrece 48 kHz |

## Instalar

1. Descarga el `.zip` de la [página de versiones](https://github.com/hugocomunica/akiyama-pulsar-mac-driver/releases) y ábrelo. El mismo archivo sirve para chips de Apple y para Intel.
2. Cierra Traktor y cualquier otro programa de audio.
3. Abre Terminal, escribe `sh ` (con un espacio), arrastra `install.sh` a la ventana y pulsa Intro.
4. Escribe la contraseña del Mac. Todo el sonido se corta un par de segundos mientras CoreAudio se reinicia.
5. Conecta la Pulsar y abre Configuración de Audio MIDI. Debe aparecer "Akiyama Pulsar" con 4 entradas y 4 salidas a 48.000 Hz.

El driver no está notarizado por Apple (hace falta una cuenta de desarrollador de pago), así que [`install.sh`](install.sh) quita la marca de descarga en la copia instalada. El script es corto: puedes leerlo antes o compilar el driver tú mismo.

Para quitarlo, haz lo mismo con `uninstall.sh`.

## Configurar Traktor

1. En Preferences > Audio Setup, elige **Akiyama Pulsar**.
2. En Output Routing, pon:

| Salida de Traktor | Salidas de la Pulsar | Por dónde suena |
|---|---|---|
| Output Master L/R | 1 y 2 | Master |
| Output Monitor L/R | 3 y 4 | Auriculares |

Empieza con el volumen bajo. En otros programas de DJ el reparto es el mismo: Master en 1/2 y auriculares en 3/4.

El driver solo se ocupa del audio. Para usar los mandos y botones necesitas un mapeo MIDI para tu programa. Para Mixxx hay [uno de dennisdebel](https://github.com/dennisdebel/Akiyama_Pulsar_Mapping), sin probar con este driver.

## Si no aparece

- Comprueba que el driver está en `/Library/Audio/Plug-Ins/HAL/PulsarAudio.driver`.
- Reinicia el Mac y vuelve a mirar Configuración de Audio MIDI.
- Comprueba que tu Mac tiene macOS 12 o posterior.

Si aparece pero no suena, revisa el cable, el reparto de salidas de arriba y que el programa esté a 48 kHz. Las [notas técnicas](docs/technical-notes.md#logs) (en inglés) explican cómo leer el registro del driver. Después, [abre una incidencia](https://github.com/hugocomunica/akiyama-pulsar-mac-driver/issues) con lo que veas.

## Compilar

Necesitas las Command Line Tools de Xcode (`xcode-select --install`). No hace falta Xcode.

```bash
git clone https://github.com/hugocomunica/akiyama-pulsar-mac-driver.git
cd akiyama-pulsar-mac-driver
./build.sh
./install.sh
```

`./test.sh` pasa las pruebas del búfer, que no necesitan la mesa, y compila las herramientas de prueba. Las [notas técnicas](docs/technical-notes.md) (en inglés) explican el protocolo USB y el diseño.

## Créditos

Creado por [Hugo Alfaro](https://github.com/hugocomunica). El driver se desarrolló con [ChatGPT (Codex)](https://openai.com/codex/). [Claude](https://claude.com/claude-code) solo ayudó a preparar este repositorio: documentación, paquete y scripts.

El plug-in deriva del ejemplo NullAudio de Apple.

## Licencia

[MIT](LICENSE). Las partes que derivan del ejemplo de Apple conservan [su propia licencia](driver/hal/LICENSE-Apple-NullAudio.txt). Las fotos del producto son de su dueño y no están cubiertas por la licencia MIT.

Proyecto independiente, sin relación con Akiyama ni respaldo de la marca. Akiyama, Traktor y los demás nombres son de sus dueños y se usan solo para identificar los productos.
