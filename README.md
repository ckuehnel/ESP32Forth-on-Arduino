# NTC-Temperaturmessung auf dem XIAO ESP32-C3 mit C++ und Forth

Dieses Repository enthält zwei Programme für denselben Messaufbau. Der XIAO ESP32-C3 misst die Spannung eines NTC-Spannungsteilers, berechnet daraus die Temperatur, zeigt sie auf dem OLED an und gibt die Messdaten über USB seriell aus. Ein Hardwaretimer gibt das Messintervall vor. Die externe LED blinkt bei der Messdatenausgabe kurz auf.

Die reine Arduino-C++-Version dient als Referenz. In der kombinierten Version übernimmt C++ die hardwarenahen Aufgaben. ESP32forth ermöglicht es, die Verarbeitung der Messwerte über die Konsole zu ändern und neue Filter im laufenden Betrieb zu definieren.

## Die beiden Varianten

| | Arduino-C++ | Arduino-C++ und ESP32forth |
| --- | --- | --- |
| Zeitsteuerung und Messung | C++ setzt beim Timerinterrupt ein Messflag und verarbeitet es außerhalb der Interruptroutine. | C++ übernimmt dieselben Aufgaben und übergibt die Temperatur als Ganzzahl in Zehntelgrad Celsius an Forth. |
| Messwertverarbeitung | Die Konsole bietet drei vorbereitete Modi: Rohwert, gleitender Mittelwert über bis zu fünf Werte (MA5) und exponentiell gleitender Mittelwert (EMA, α = 0,25). | Forth skaliert den Wert und ruft das aktuell eingebundene Filterwort auf. Rohwert und MA5 sind vorbereitet. Weitere Filter lassen sich an der Konsole definieren. |
| Ausgabe | C++ zeigt den verarbeiteten Wert auf dem OLED an und gibt Rohwert und Ergebnis seriell aus. | Forth reicht das Ergebnis zur Anzeige und seriellen Ausgabe an C++ zurück. |

## Aufbau und Start

1. Einen **Seeed Studio XIAO ESP32-C3** auf das **XIAO Expansion Board mit SSD1306-OLED** stecken. Den NTC-Spannungsteiler am Grove-Analoganschluss **A0** anschließen. Die Programme sind für einen 100-kΩ-NTC bei 25 °C mit β = 4250 K ausgelegt. Der NTC liegt zwischen 3,3 V und A0, der 100-kΩ-Festwiderstand zwischen A0 und GND.
2. Die Anode der externen LED über **330 Ω** mit **D10** verbinden und die Kathode an **GND** anschließen.
3. In der Arduino IDE das Board **XIAO_ESP32C3** aus dem Boardpaket **esp32** (3.x) auswählen und die Bibliothek **U8g2** installieren. Den gewünschten Sketch öffnen und hochladen. Der Einstiegspunkt der kombinierten Version ist [ESP32forth.ino](ESP32forth/ESP32forth.ino).
4. Den seriellen Monitor oder ein Terminal mit **115200 Baud** öffnen und Befehle mit Enter abschließen. Beide Varianten starten standardmäßig mit **1 s** Messintervall und geben Messdaten als **JSON Lines (JSONL)** aus.

## Arduino-C++ über die Konsole bedienen

```text
interval 5
filter ma5
filter ema
filter raw
```

`interval 5` setzt das Messintervall auf fünf Sekunden. Zulässig sind ganze Sekunden von 1 bis 900. Jeder `filter`-Befehl aktiviert den genannten Modus und setzt den Filterzustand zurück.

## Einen Forth-Filter im laufenden Betrieb ergänzen

Diese Zeilen nacheinander an der Forth-Konsole eingeben:

```forth
5 ntc-interval!
: plus-half ( t10 -- t10 ) 5 + ;
' plus-half is ntc-filter
```

`plus-half` ist ein kleines Beispiel für eine Messwertkorrektur. Es addiert fünf Zehntelgrad, also **0,5 °C**. `ntc-filter` ist ein mit `defer` definiertes Forth-Wort. Mit `is` wird ihm die neue Definition zugewiesen. Bei der nächsten Messung erscheint auf dem OLED der korrigierte Wert. Im JSONL-Datensatz liegt `filtered_c` bei unveränderter Standardskalierung um 0,5 °C über `raw_c`. Das Feld `filter` enthält `plus-half`. Der Sketch läuft dabei weiter.

Für den gleitenden Mittelwert den Filterzustand mit `ma5-reset` zurücksetzen und dann `' ma5 is ntc-filter` eingeben. Mit `' ntc-unfiltered is ntc-filter` lässt sich der Filter wieder abschalten.

Eine an der Konsole eingegebene Definition liegt zunächst im RAM. Soll sie nach jedem Neustart verfügbar sein, können die Definition und die Zuweisung in `/spiffs/autoexec.fs` hinterlegt werden.

## Aufbau der kombinierten Version

- [ESP32forth/ESP32forth.ino](ESP32forth/ESP32forth.ino) enthält die Forth-Laufzeitumgebung und startet die Temperaturanwendung.
- [ESP32forth/ntc_app.h](ESP32forth/ntc_app.h) enthält Timer, ADC-Abfrage, NTC-Berechnung und Ausgabe in C++.
- [ESP32forth/userwords.h](ESP32forth/userwords.h) bindet die C++-Funktionen als Forth-Wörter ein und enthält den beim Start geladenen Forth-Code.
- [ntc-filter.fs](ntc-filter.fs) enthält den Forth-Anwendungsteil als separat lesbaren Quelltext.
