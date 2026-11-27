# MFX90 - Guida per i beta tester

Grazie per l'aiuto. MFX90 e' un plugin audio (VST3 + programma standalone) che ricrea un
multieffetto digitale da rack del 1985: 30 programmi di fabbrica (riverberi, delay, chorus,
flanger, pitch shifter, gate, compressore...), 60 memorie utente, pannello frontale come
l'originale. E' software libero (licenza GPLv3) e gratuito.

Questa e' una **beta**: funziona, ma cerchiamo proprio i problemi. Ogni segnalazione conta,
anche piccola ("questo testo e' tagliato", "qui mi aspettavo un altro comportamento").

---------------------------------------------------------------------------------------------
## 1. Cosa scaricare

Dalla pagina della release (il link che hai ricevuto), sezione **Assets**:

- Windows: `MFX90-windows-x64-<versione>.zip`
- Linux:   `MFX90-linux-x64-<versione>.zip`

Dentro ogni zip ci sono: `MFX90.vst3` (il plugin), il programma standalone (`MFX90.exe` su
Windows, `MFX90` su Linux), questa guida, la scheda d'ascolto e la licenza.

Requisiti:

- **Windows** 10 o 11 a 64 bit. Non serve installare altro.
- **Linux** a 64 bit (x86-64) recente: Ubuntu 24.04 o successive, Linux Mint 22, Debian 13,
  Fedora 39 o successive, Arch e derivate. Le versioni piu' vecchie (es. Ubuntu 22.04) per ora
  **non** sono supportate: se hai solo quelle, scrivimelo.
- Un programma host che carichi plugin **VST3** (Reaper, Ardour, Bitwig, Cubase, Studio One,
  FL Studio, Carla, ...). Oppure usa direttamente il programma standalone.
- Mac: non ancora disponibile.

---------------------------------------------------------------------------------------------
## 2. Installazione

### Windows

1. Estrai lo zip (tasto destro > "Estrai tutto").
2. Copia la cartella **`MFX90.vst3`** in `C:\Program Files\Common Files\VST3\`
   (serve il permesso di amministratore).
3. Avvia l'host e fai la scansione dei plugin se non la fa da solo. MFX90 compare tra gli
   effetti del produttore **botfly7019**.
4. Standalone: `MFX90.exe` si avvia da dove si trova. Al primo avvio Windows puo' mostrare
   "Windows ha protetto il PC" (il programma non e' firmato): **Ulteriori informazioni >
   Esegui comunque**. In alto a sinistra nella finestra c'e' "Options > Audio/MIDI Settings"
   per scegliere scheda audio e ingressi.

### Linux

1. Estrai lo zip.
2. Copia la cartella **`MFX90.vst3`** in `~/.vst3/` (crea la cartella se non esiste):
   `mkdir -p ~/.vst3 && cp -r MFX90.vst3 ~/.vst3/`
3. Avvia l'host e fai la scansione dei plugin.
4. Standalone: `chmod +x MFX90 && ./MFX90` (funziona con ALSA o JACK/PipeWire).

Per disinstallare basta cancellare la cartella `MFX90.vst3` (e lo standalone). Le impostazioni
stanno in `%APPDATA%\MFX90` (Windows) o `~/.config/MFX90` (Linux).

---------------------------------------------------------------------------------------------
## 3. Come si usa (in breve)

Il pannello funziona come quello dell'unita' originale:

- **MEMORY** su/giu' sceglie il numero (lampeggia), **RECALL** lo richiama. 1-30 = programmi
  di fabbrica (sola lettura), 31-90 = memorie utente.
- **PARAMETER** scorre i parametri del programma sul display, **-1 / +1** li modificano
  (tenendo premuto si ripete). **BAL / OUT** regola il bilanciamento effetto / originale e il
  livello d'uscita.
- **STORE** salva il programma modificato in una memoria utente (31-90).
- **BYPASS**, **POWER** (spegne il plugin, il segnale passa diretto), **UTILITY** (MIDI e
  altre impostazioni), **FOOT TRIGGER** (attivazione manuale di gate e freeze).
- L'indicatore **INPUT** mostra il livello d'ingresso: picchi intorno a -12 dBFS sono ideali.
- L'**ingranaggio** in basso a destra nella finestra del display apre le impostazioni:
  CONVERTERS (VINTAGE = suono dei convertitori dell'epoca, HI-FI = banda piena), ROM MODE,
  A/B LISTENING, esportazione / importazione delle memorie utente, informazioni.

**ROM MODE (facoltativo).** Chi possiede legalmente il dump del firmware dell'unita' originale
(versione 1.2) puo' caricarlo da ingranaggio > ROM MODE > LOAD ROM FILE: allora MFX90 esegue il
firmware originale (LED "ROM" acceso). **Il file ROM non e' incluso e non va chiesto ne' fatto
circolare**: senza ROM il plugin funziona completamente con il suo motore interno.

---------------------------------------------------------------------------------------------
## 4. Cosa provare

Non serve provare tutto: scegli quello che usi davvero e segna cosa hai provato. Le prove sono
in ordine di importanza.

1. **Installazione e avvio**
   - Il plugin compare nell'host e si apre? Lo standalone si avvia?
   - La finestra si vede intera e nitida? (su Windows prova anche con la scala dello schermo
     al 125 / 150 %)
2. **Uso normale**
   - Percorri i 30 programmi di fabbrica su materiale vario (voce, chitarra, batteria, synth).
   - Modifica parametri, salva in una memoria utente, richiamala.
   - Senti click, rumori, distorsioni, salti di volume, silenzi improvvisi? Quando?
3. **Progetto dell'host**
   - Salva il progetto, chiudi l'host, riapri: programma, parametri e memorie utente tornano
     uguali?
   - Automazione di un parametro dall'host; cambio programma dall'host o via MIDI Program
     Change.
   - Piu' istanze di MFX90 nello stesso progetto.
4. **Impostazioni audio**
   - Frequenze di campionamento diverse (44.1 / 48 / 96 kHz) e buffer piccoli / grandi.
   - Render / esportazione offline del progetto: il file esportato suona come la riproduzione?
   - Allineamento: il suono dell'effetto e' a tempo con le altre tracce? (I programmi GATE,
     COMPRESSOR e TRIGGERED PAN ritardano volutamente l'effetto di qualche millisecondo, come
     l'unita' originale.)
   - Carico della CPU indicato dall'host.
5. **Funzioni particolari** (se ti interessano)
   - FOOT TRIGGER con GATE / FREEZE; note MIDI con PITCH CHANGE (BASE KEY).
   - UTILITY: canale MIDI, tabelle dei program change.
   - Esportazione / importazione delle memorie utente dall'ingranaggio.
6. **Solo con ROM MODE**: caricamento della ROM, ROM OFF / ON, ascolto comparato A / B con la
   **scheda d'ascolto** (`scheda_ascolto_AB.txt`, istruzioni dentro).

---------------------------------------------------------------------------------------------
## 5. Come segnalare

Manda una email a **botfly7019@gmail.com** con oggetto `MFX90 beta - <breve titolo>`, oppure,
se hai un account GitHub, apri una "Issue" nel repository (c'e' un modulo gia' pronto).

Copia e compila questo schema:

    Versione di MFX90:        (il nome dello zip, es. v0.9.0-beta.1; oppure ingranaggio > ABOUT)
    Sistema operativo:        (es. Windows 11, Ubuntu 24.04)
    Host e versione:          (es. Reaper 7.2, oppure standalone)
    Scheda audio / driver:    (es. Focusrite, ASIO; PipeWire)
    Frequenza e buffer:       (es. 48 kHz, 256 campioni)
    ROM MODE:                 si' / no
    Programma / memoria:      (es. 11 CHORUS A, oppure memoria 35)
    Cosa ho fatto:            (passi per ripetere il problema)
    Cosa mi aspettavo:
    Cosa e' successo:
    Si ripete sempre?         si' / a volte / una volta sola

Allegati utili: una schermata, un breve file audio (prima / dopo), il progetto dell'host se
piccolo. Per un crash, se l'host mostra un rapporto o un log, allegalo.

Anche le impressioni sul suono sono benvenute ("il chorus mi sembra piu' cupo dell'originale",
"il riverbero 3 ha una coda metallica").

---------------------------------------------------------------------------------------------
## 6. Limiti noti di questa beta

- In ROM MODE, PITCH CHANGE D e FREEZE A/B non sono ancora fedeli (livello basso, artefatti).
- Nell'ascolto A/B il motore interno non riproduce FREEZE (resta muto).
- Alcuni testi del display del motore interno hanno un formato diverso dall'unita' originale.
- Linux: solo distribuzioni recenti (vedi requisiti); Mac non disponibile.
- La grafica e' ancora essenziale: la resa realistica arrivera' dopo la beta.
