# Compases con acordes (como Moises)

Estado: **hecho** — acordado el 2026-12-12; Héctor eligió la vista el 2026-12-31.

## Qué se eligió

Ni panel ni pestaña con cuadrícula (las dos maquetas que vio): **una franja que se recorre con la música**, entre los
controles y las pistas. Las pistas, la mezcla y el letrero grande de acordes se quedan. Reemplaza lo que abajo se dice de
la cuadrícula y del autoscroll.

- Una línea blanca fija al 25 % del ancho marca lo que suena; la franja corre hacia la izquierda de forma continua, con
  unos 4 compases a la vista (3 por venir).
- Número y raya en cada compás, rayitas en cada tiempo, y un bloque por acorde tan ancho como dura: el que suena en azul,
  los pasados atenuados. Salen todos los acordes del compás; si el bloque es angosto, la letra se achica.
- Clic en un compás: la reproducción salta a su inicio.
- La posición sale del transporte (`ChordStrip::Follower` solo suaviza entre una lectura y otra), menos la latencia de
  salida que reporta la interfaz. En pausa no se repinta.
- Con cambio de tono, los acordes salen transportados en la franja y en el letrero grande, escritos con sostenidos como
  los del análisis.
- Con tramo, los compases se cuentan desde su inicio; fuera de él dice «Fuera del tramo». Sin análisis, la franja es baja
  y lo dice; sin acordes, quedan los compases y un aviso. En un proyecto sin canción no aparece.

## Qué queremos

Hoy Velody muestra el acorde que suena y el que sigue («Em → Bm», `SongInfo::ChordDisplay`). Moises, en su
versión nueva, además muestra la canción **por compases**: una cuadrícula numerada donde cada compás dice el
acorde con el que empieza, y así se ve de un vistazo con qué acorde arranca la canción y cada parte.

- Compases numerados, en filas de 4, cada uno con el acorde con el que empieza (y un segundo acorde si cambia a
  medio compás).
- El compás que suena va resaltado y la vista lo sigue al reproducir.
- Clic en un compás → la reproducción salta a su inicio.
- El primer compás con música deja claro el acorde con el que inicia la canción.

## Qué ya existe (no hay que analizar nada nuevo)

Todo sale del análisis que ya está en el `.velody` de cada canción (`detect_bpm.py`):

- `beatTimes` — los pulsos; `Metronome::smoothBeatGrid` los limpia.
- `detectedDownbeatShift` / `downbeatShift` — cuál pulso es el 1 del compás; `Metronome::isGridAccent` ya lo usa
  para acentuar el metrónomo.
- `chords` — cambios de acorde con su tiempo (`Metronome::SongMeta::chords`, `"N"` = sin acorde).
- `SongInfo::chordIndexAt` / `chordLabel` — el acorde que suena en un instante.

## Cómo hacerlo

1. **Lógica pura** (`Source/Bars.h`, con pruebas en `Tests/BarsTests.cpp`): de la rejilla suavizada + el
   desplazamiento del 1 → lista de compases `{ número, inicio, fin, acordes[] }`, en 4/4. A cada compás le toca
   el acorde que suena en su inicio y los cambios que caen dentro (agrupando los cambios de menos de un pulso).
   Respeta el recorte de inicio/fin (`Trim.h`) y el inicio de la música (`SongInfo`). **Hecho.** Detalles:
   - Los cambios de acorde se ubican por pulso, no por tiempo: el análisis los pone en los pulsos sin suavizar, y
     comparando tiempos un cambio justo en el 1 podía caer en el compás anterior.
   - Si la música entra a medio compás (anacrusa), ese pedazo es el compás 0 y el 1 es el primero completo.
   - Con recorte, los compases se cuentan desde el inicio del recorte.
2. **Vista** (`Source/ui/ChordStrip.h`, con pruebas en `Tests/ChordStripTests.cpp`): la franja. **Hecho.**
3. **Dónde va**: entre los controles y las pistas. **Decidido.**
4. **Pruebas**: unitarias de la lógica (compás con cambio a la mitad, canción que empieza en anacrusa, sin acordes,
   rejilla vacía) y de la franja (sigue al transporte en reproducción, pausa, salto y bucle; clic en un compás; textos que
   caben en su bloque). **Hecho.**

## Límites conocidos

- La cuadrícula es tan buena como el análisis: si el 1 detectado está mal, todos los compases quedan corridos.
  **No** se agrega un «corregir el 1 a mano» (decisión del README: no se porta); si pasa seguido, se mejora la
  detección.
- Solo 4/4 por ahora. Canciones en 3/4 o 6/8 se verían mal; detectar el compás sería otro paso.
- En partes con mucha distorsión o sin armonía, los acordes detectados pueden salir raros (igual que en Moises).
