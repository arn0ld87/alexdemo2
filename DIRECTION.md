# Der fünfte Faden

Arbeitstitel der Demo `alexdemo-64k`. Dieses Dokument ist der Maßstab für Bild, Ton und Schnitt. Ändert sich die Richtung, wird es zuerst hier geändert.

Seit Spec.md v3.1 vom 17.12.2026 ist die Dateigröße frei. Der historische Programmname bleibt erhalten.

## Kernidee

Im Dunkeln fängt ein einzelner loser Seidenfaden Licht. Er gehört zu einem Knäuel aus 1.600 Fäden, das mit einem Ruck straff gezogen wird, als Gewölbe aus Saiten um uns steht, zum Instrument wird und sich dann selbst zu Stoff verwebt, in einer einzigen Einstellung. Wir sind zu nah dran, um zu sehen, dass dabei ein Wort entsteht. Erst wenn der fehlende fünfte Ton kommt, fällt Licht auf das Gewebe, und dort steht „Alex“.

## Die eine Regel

**Spannung T (0 bis 1).** Jeder sichtbare Faden ist eine klingende Saite. Im Bild ist (1−T) Kringel, Durchhang und Drift, im Ton ist (1−T) Reibung, Verstimmung und Dämpfung. Die Tonhöhe folgt √T wie bei einer echten Saite.

**Die Bindung ist die Partitur.** Fünf Schäfte sind in Quinten gestimmt: D3, A3, E4, H4, Fis5.

| Bindung | Schäfte | Es klingt |
| --- | --- | --- |
| Leinwand | 0 1 | D A |
| Köper | 0 1 2 3 | D A E H, ohne Terz |
| Atlas, fünfbindig | 0 2 4 1 3 | D E Fis A H, die ganze Durpentatonik |

Der fünfte Faden ist also das Fis: die Durterz, der fünfte Teilton von D und der letzte fehlende Ton der D-Dur-Tonleiter. Er wird 45 Sekunden lang verweigert und kommt zusammen mit dem Namen. Form: 25 Takte, fünf mal fünf.

**Eine Partitur** speist Synthesizer und Bild. Ihre Ereignisse (Zeit, Schaft, Stärke, Ort) treiben beides: Was klingt, bewegt sich, und was sich bewegt, klingt. Dazu kommen die Striche, also die gestrichenen Noten von Streichern und Bass mit Anfang und Dauer, und die Töne des Reibens. Die Regeln der Harmonie gelten für alles zusammen, `make test` prüft sie. Begriffe: [CONTEXT.md](CONTEXT.md).

## Bild

**Ein einziges Grundelement:** der Seidenfaden. Kein Webstuhl, kein Raum, kein Boden. Feiner Flusen schwebt im Licht.

**Material:** Seide mit zwei Glanzlappen entlang der Faser, einer scharf und fast weiß, einer breit und von der Färbung getönt, dazu Durchlicht und gedrehte Filamente. Fäden werfen Schatten aufeinander. Flaches, dicht gepacktes Profil, damit der Stoff nach Seide aussieht und nicht nach Strick.

**Licht:** eine schmale, warme Lampe, geführt wie in der Hand, dazu eine kalte Aufhellung fünf bis sechs Blenden darunter. Der Hintergrund ist schwarz, der dunkle Raum des Zuschauers geht ins Bild über.

**Kamera:** eine Einstellung ohne Schnitt. Haar, Gewölbe, Webfach, Stoff, und am Ende wieder ein Haar. Die feine Handunruhe verschwindet in dem Maß, in dem die Spannung steigt. Beim Wechsel ins Webfach folgt die Schärfe dem ersten roten Schuss bis an die Webkante. Der Lichtakzent erreicht sein Maximum beim Anschlag. Ab 45,0 s steht die Kamera ruhig.

### Palette

| Abschnitt | Farben |
| --- | --- |
| 0 bis 20 s | Fast farblos: Schwarz `#040406`, kaltes Silber `#2A3442`, Rohseide `#CFCBC0` |
| 20 bis 27,5 s | Spannung wärmt: Elfenbein `#EFE3C8`, blassgoldener Glanz `#FFD9A0` |
| 27,5 bis 42,5 s | Die einzige echte Farbe: Krapprot `#A8201A`, Glut `#FF6A3C`, Schuss für Schuss mehr |
| 42,5 bis 45 s | Schwarz, darin ein Hauch kalter Haarlinien (etwa 2 %) |
| 45 bis 57,5 s | Elfenbein, Krapprot und Gold im vollen Akkord |
| 57,5 bis 62,5 s | Glut, ein silberner Faden, Schwarz |

Kein Blau-Orange-Look, kein Regenbogen. Helligkeit oberhalb von SDR-Weiß (EDR, bis Faktor 2) ist den Lichtmomenten ab 45,0 s vorbehalten, damit der Name das Hellste ist, was dieses Display gezeigt hat.

### Motive

- **Der erste Faden** eröffnet allein und lose und schließt allein und gespannt, in identischer Einstellung.
- **Das laufende Glanzlicht:** Licht läuft den Faden entlang, wenn er klingt.
- **Die Lücke:** Die steigende Figur D A E H greift nach einem fünften Ton, der nicht kommt. Schon das erste Glanzlicht spielt sie. Im Gewölbe gehört jedem Ton ein Fünftel des Kreises, das fünfte Fünftel bleibt dunkel.
- **Die Ratsche:** Zug wird hörbar, erst unregelmäßig, dann als Puls.
- **Der Schuss:** quer durchs Bild und quer durchs Stereobild, abwechselnd von links und rechts.
- **Der Tausch:** Im Damast sind Figur und Grund dieselbe Bindung, einmal gewendet. Wechselt das Licht die Seite, tauschen Hell und Dunkel.

## Musik

| | |
| --- | --- |
| Tempo | 96 BPM, 4/4. Schlag 0,625 s = 30.000 Samples, Takt 2,5 s, Sechzehntel 7.500 Samples |
| Länge | 25 Takte = 62,5 s |
| Tonart | D, bis 45,0 s ohne Terz, dann D-Dur |
| Lautheit | −13 LUFS integriert, Beginn um −22, Höhepunkt um −10 |

**Instrumente, alle aus Fäden unter Zug:** gezupfte Saiten (Wellenleiter mit Dispersion, Zupfort und spannungsabhängiger Dämpfung), gestrichene Saiten (je sieben leicht verstimmte Spieler aus Wellentabellen), dazu das Reiben (ein Stereorauschen durch Resonatoren, deren Güte von etwa 1 auf 170 steigt, sodass es bis zum Ruck buchstäblich zu Tönen wird), Bass als dicke gestrichene Kordel mit kräftigen Teiltönen 2 bis 8, Anschlag der Weblade als Trommel (Körper 160 bis 240 Hz), Ratsche als hohes Schlagwerk (1 bis 3,5 kHz), Schuss als wanderndes Rauschen. Hall als rückgekoppeltes Netzwerk, der mit der Kamera wächst: 0,4 s nah, 1,5 s im Gewölbe, 3 s ab dem Dunkel.

**Harmonik:** Die vier Saiten D A E H bleiben von 20 bis 37,5 s gleich, nur der Bass deutet sie um (D, G, E, A, G). Die Beschleunigung läuft auf die Dominante A2 zu, darüber steht der Vorhalt D nach Cis. Im Höhepunkt wandert der Bass D, H, G, A, D.

**Regeln, die nicht gebrochen werden**

1. Kein Fis vor 45,0 s, auch nicht als fünfter Teilton. Er wird in Bass, Bogen und Zupfklang unterdrückt, solange D Grundton ist. Das H über dem G-Bass ist als warme Ahnung gewollt.
2. Cis erklingt nur an zwei Stellen: über dem A der Beschleunigung und im A-Takt des Höhepunkts, jeweils als Auflösung von D.
3. Vor 20,0 s sind alle Saiten zu tief: am Anfang rund 790 Cent, kurz vor dem Ruck noch rund 320. Jeder Klick der Ratsche zieht den ganzen Akkord ein Stück höher. Der Ruck stimmt ihn, er spielt nicht nur einen Akkord.
4. Das Fis gegen D ist rein (5:4). Liegende Stimmen werden je Akkord rein gestimmt.
5. Die gestrichene Linie trägt den Höhepunkt, die Sechzehntelreihe liegt 6 bis 9 dB darunter. Trocken, ungleichmäßig, mit Griffgeräusch, damit es nicht nach Harfen-Preset klingt.
6. Musik ab der ersten Sekunde, auch auf kleinen Lautsprechern: Der lose Akkord und die vier Töne des Glanzlichts liegen über 130 Hz und mindestens 20 dB über dem Knistern.
7. Bis 20,0 s liegt ein Schleier über den Höhen, der Ruck hebt ihn. Bei 45,0 s öffnet sich die oberste Oktave, im selben Moment geht das Licht im Bild über Weiß hinaus.

## Ablauf

| Zeit (s) | Takt | Bild | Musik | Synchronpunkt und Übergang |
| --- | --- | --- | --- | --- |
| **1 Entstehung** | | | | |
| 0 bis 10 | 1–4 | Schwarz. Ab 0,8 s läuft ein Glanzlicht einen einzelnen Faden entlang. Später öffnen sich unscharfe Fäden zu breiten, durchscheinenden Bändern. Flusen glimmt. | Ein loser, verstimmter Streicherakkord atmet ab 0 s. Ab 0,8 s spielt das Glanzlicht die Frage D A E H, dazu schlaffe, tiefe Zupfer und das Reiben von Seide | Jedes Aufblitzen ist ein Ton an seinem Ort im Stereobild. Jeder Zupfer lässt genau einen sichtbaren Faden zittern. |
| 10 bis 20 | 5–8 | Rückfahrt durch das Knäuel. Mit jedem Klick reißt eine Gruppe gerader, zittert, steht. | Ratsche bei 10,0 / 11,9 / 13,1 / 14,7 / 15,6 s, ab 16,25 s auf Vierteln: der Puls entsteht. Ab 19,375 s ein Schlag Stille. | Ein Klick, ein Ruck, ein höherer Akkord. T steigt in zehn Stufen auf 0,64. |
| **2 Verwandlung** | | | | |
| 20,0 | 9 | **Der Ruck.** Eine Front läuft in 0,35 s durchs Bild. Jeder Faden schnappt zur Geraden, zusammen bilden sie ein Hyperboloid um die Kamera: zwei gegenläufige Scharen, in der Mitte ein schwarzes Auge. | Lautester Kontrast der ersten Hälfte: offener Klang D A E H, erster echter Bass, die Tonhöhe rastet mit Überschwinger ein | Übergang von Chaos zu Ordnung als körperlicher Schlag |
| 20 bis 27,5 | 9–11 | Das Gewölbe dreht sich langsam auf. Gezupfte Fäden schwingen, Licht läuft an ihnen zum Auge. Ab 25,0 s rollt es sich ab: Die eine Schar wird zur oberen, die andere zur unteren Ebene des Webfachs, das Auge schließt sich zum Horizont. | Figur D A E H in Achteln, auf Schlag 3 die Lücke. Bass D, ab 25,0 s G | Jeder Ton lässt sein Fünftel des Kreises aufleuchten, D A E H steigen im Uhrzeigersinn. Das Fünftel unten bleibt dunkel. Der Basswechsel öffnet das Fach. |
| 27,5 bis 37,5 | 12–15 | Ein roter Faden schießt quer durch das Fach. Weben in Nahsicht: Leinwand, ab 32,5 s Köper. Nur die Webkante ist beleuchtet. | Schuss und Anschlag als Trommel: Halbe, ab 32,5 s Viertel, ab 35 s Achtel. Ratsche im 3+3+2 dagegen. | Der Anschlag ist das Bild, in dem der Schuss sitzt. Der erste Schuss steht lange genug, um das Prinzip zu verstehen. |
| 37,5 bis 42,5 | 16–17 | Die Kamera zieht zurück, der Köper wird zu Atlas. Ab 40,4 s entstehen die Buchstaben, genau dann verengt sich das Licht auf die Webkante, die als glühende Linie nach oben rast. | Der Anschlag beschleunigt von 3,2 auf 110 Schläge pro Sekunde und wird zum Ton A2. Darüber Streicher, D nach Cis. | Die Zahl der Schüsse ist die Höhe des Stoffs, ihre Rate ist die Tonhöhe. Licht und Ton reißen bei 42,5 s gemeinsam ab. |
| 42,5 bis 45 | 18 | **Dunkel.** Nur Haarlinien. Auf vier Schlägen streift Licht je einen Buchstaben und verlischt wieder. | Im Nachhall die Figur ein letztes Mal, in Vierteln: D, A, E, H | Vier Saiten, vier Buchstaben. Die Frage steht im Raum. |
| **3 Auflösung** | | | | |
| 45,0 | 19 | **Das Wort.** Jede Bewegung hält an. Volles Licht auf „Alex“, Krapprot auf Elfenbein. | **Fis.** Volles Ensemble, D-Dur, die Tonleiter ist vollständig | Der fünfte Ton, das Licht und das ganze Wort im selben Bild |
| 45 bis 57,5 | 19–23 | Fünf Lichtzustände, je Takt einer: 45,0 beide Lampen, still · 47,5 Licht von oben, das Rot glüht, der Grund versinkt · 50,0 Tiefflug über die Atlasfäden · 52,5 Licht von der Seite, dunkle Schrift auf Elfenbein, nach einer Halben umgekehrt · 55,0 beide Lampen, ruhigstes Bild | Reihe D E Fis A H in Sechzehnteln, 16 Umläufe in 5 Takten, sie trifft erst bei 57,5 s wieder auf den Takt. Gestrichene Linie in Halben, zweimal, beim zweiten Mal höher. Bass D, H, G, A, D. Bei 50,0 s läuft die Reihe rückwärts. | Basswechsel drehen das Licht. Ab 47,5 s läuft von jedem Taktanfang eine Welle durch den Stoff. Jede Sechzehntel lässt ihre Fäden glimmen. |
| 57,5 bis 60 | 24 | Das Wort wird weich und versinkt im Dunkeln, davor tritt ein gespannter Faden ins Licht. Er schwingt mit 5, 4, 3, 2 Bäuchen. | Letzte Ratsche, dann die Teiltöne 5, 4, 3, 2 von D: Fis, D, A, D, je ein Schlag | Countdown: Die Zahl der Bäuche ist die Nummer des Teiltons |
| 60 bis 62,5 | 25 | Ein einziger Bogen, gleiche Einstellung wie bei 0,8 s. Er schwingt aus, wird zur geraden Linie, das Licht läuft aus dem Bild. Schwarz ab 61,5 s. | Teilton 1: dieselbe Saite wie bei 0,8 s, jetzt rein und mit mitschwingendem D-Dur. Ausklang. | Der letzte Ton beantwortet den ersten. |

## Synchronität

Die Audioposition ist die einzige Uhr. Die Bildzeit ist der Moment, in dem ein Sample tatsächlich zu hören ist (Zeitstempel der Audioausgabe plus Gerätelatenz), bezogen auf den Moment, in dem das Bild auf dem Panel erscheint. Alles Sichtbare ist eine geschlossene Funktion dieser Zeit, ohne Simulationszustand. Dadurch ist jeder Zeitpunkt direkt anspringbar.

## Technischer Rahmen

Gerasterte Fadengeometrie statt Raymarching. Zielbudget höchstens 10 ms GPU in der teuersten Sekunde, gemessen auf dem warmen, lüfterlosen Gerät. Unscharfe Fäden werden als weiche Bänder über die scharfen geblendet. Glanz wird mit der projizierten Fadenbreite weicher, Fäden werden nie dünner als ein Pixel.

Historische Messung vor der getrennten Erfassung von Szene und Film am 17.12.2026 bei 2560 × 1664 mit 4× MSAA: 2 ms am Anfang, 8 bis 11 ms im Knäuel (teuerste Stelle bei 11 s), 4 bis 10 ms im Rest. Aktuelles Verfahren und Grenzen stehen in [Technik](docs/technik.md).

## Prüfsteine

Vier Standbilder entscheiden vor jeder Feinarbeit, ob das Material trägt: der einzelne Faden bei 3 s, das Gewölbe bei 23 s, die Webkante bei 33 s, das Wort bei 46 s. Sieht eines davon nicht nach Seide unter einer Lampe aus, wird zuerst die Schattierung korrigiert.

Größte Risiken:

1. Moiré und Flimmern bei feinen parallelen Fäden (um 22 s und 37,5 bis 42,5 s), geprüft in Bewegung, nicht am Standbild.
2. Das Knäuel sieht nach Sinuskurven aus statt nach Faden. Bündel, Knicke, Schlaufen, Kontaktschatten.
3. Der Stoff wirkt wie Korbgeflecht. Fadenzahl (200 bis 400 Kettfäden im Bild) und Profil am Standbild entscheiden.
4. Der Höhepunkt ist ruhiger als der Ruck bei 20 s und muss ihn über Licht, Klangfülle und Stillstand übertreffen.

## Herkunft der Richtung

Fünf Entwürfe, blind bewertet von drei Juroren (Demoszene, Musik, Metal-Technik), die Auswahlfrage zusätzlich durch Jev. Alle setzten diesen Entwurf auf Platz 1. Verworfen: ausgerichtete Nadelschwärme, Glasstäbe zwischen Polarisatoren, flüssiges Metall als Wellenfunktion, Zoom über Glasperlen. Nach der Kritik geändert: hörbare Lücke statt stillschweigend fehlender Terz, Beschleunigung auf die Dominante statt auf die Tonika, Buchstaben im Dunkeln statt eines Lichtwischers, Stillstand bei 45,0 s, Countdown der Teiltöne am Schluss.
