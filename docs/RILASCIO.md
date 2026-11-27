# MFX90 - Come pubblicare una beta (note per il manutentore)

Flusso: ogni push su `main` compila Linux e Windows (artefatti nella scheda Actions, per le
prove). Un **tag** `v...` fa in piu' una **release** pubblica con gli zip pronti, la guida per i
tester e la scheda d'ascolto. Un tag con un trattino (`v0.9.0-beta.1`, `v1.0.0-rc.1`) diventa
una **pre-release**; senza trattino (`v1.0.0`) una release normale.

I comandi sono per la copia locale del repository (su minifed:
`/opt/projects/MFX90/Claude/MFX90_v0.9`).

---------------------------------------------------------------------------------------------
## A. Prima volta: dallo stato attuale alla prima pre-release

1. Applica le patch ricevute (due commit: la correzione 0.9 + LICENSE, poi release e guide):

       [host] cd /opt/projects/MFX90/Claude/MFX90_v0.9
       [host] git status                     # deve essere pulito, su main
       [host] git pull                       # allinea con GitHub
       [host] git am ~/Scaricati/000*.patch   # applica i commit in ordine
       [host] git log --oneline | head -4

2. Controllo anti-ROM prima di ogni push (strumenti RE v5, cartella `re`):

       [host] python3 -I <cartella re>/check_rom.py .     # atteso: "problems: 0"

3. Pubblica i commit e aspetta la build (circa 5 minuti), che deve venire verde. Questa volta
   verifica anche il runtime Windows statico: dopo, lo standalone non deve chiedere DLL
   VCRUNTIME.

       [host] git push

4. Crea il tag della beta e pubblicalo:

       [host] git tag -a v0.9.0-beta.1 -m "MFX90 0.9.0 beta 1"
       [host] git push origin v0.9.0-beta.1

5. Scheda **Actions**: parte una nuova esecuzione col nome del tag, con tre job: i due build e
   **release**. Quando e' verde, apri la pagina **Releases** (colonna destra della pagina
   principale del repository, oppure `https://github.com/botfly7019/MFX90/releases`).
   Deve esserci "MFX90 0.9.0-beta.1" con l'etichetta **Pre-release** e, in Assets:
   - `MFX90-linux-x64-v0.9.0-beta.1.zip`
   - `MFX90-windows-x64-v0.9.0-beta.1.zip`
   - `GUIDA_TESTER.md`, `scheda_ascolto_AB.txt`
   (piu' i due archivi dei sorgenti che GitHub aggiunge da solo).

6. Prova tu per primo lo zip Windows **scaricato dalla release** (si scarica senza login) su un
   PC che non ha mai avuto MFX90, se possibile.

7. Manda ai tester il link della release (sotto c'e' un messaggio pronto):

       https://github.com/botfly7019/MFX90/releases/tag/v0.9.0-beta.1

8. Facoltativo, una volta sola: le etichette usate dai moduli delle Issue e le notifiche.

       [host] gh label create beta --color FBCA04 --description "Segnalazioni dei beta tester" -R botfly7019/MFX90
       [host] gh label create ascolto --color 1D76DB --description "Impressioni d'ascolto" -R botfly7019/MFX90

   Per ricevere una email a ogni nuova Issue: pagina del repository > **Watch** > All Activity
   (o Custom > Issues).

---------------------------------------------------------------------------------------------
## B. Beta successive

1. Correzioni: commit e push su `main` come sempre; aspetta la build verde.
2. Facoltativo: note della release in `docs/release-notes/v0.9.0-beta.2.md` (commit e push
   PRIMA del tag). Senza quel file si usano le note generiche `docs/release-notes/default.md`.
3. Nuovo tag con numero crescente e push:

       [host] git tag -a v0.9.0-beta.2 -m "MFX90 0.9.0 beta 2"
       [host] git push origin v0.9.0-beta.2

4. Avvisa i tester con il nuovo link; le release vecchie restano disponibili.

Numerazione: `v0.9.0-beta.N` per le beta della 0.9, `v1.0.0-rc.N` per le candidate alla 1.0,
`v1.0.0` per la versione finale (release normale, non pre-release).

---------------------------------------------------------------------------------------------
## C. Se qualcosa va storto

- **Il job release fallisce** (o hai taggato il commit sbagliato): cancella release e tag, poi
  ricreali sul commit giusto.

      [host] gh release delete v0.9.0-beta.1 -R botfly7019/MFX90 --yes   # se la release esiste
      [host] git push --delete origin v0.9.0-beta.1
      [host] git tag -d v0.9.0-beta.1
      (correzione, commit, push, poi di nuovo il punto A.4)

- **Un build fallisce**: apri il job rosso, il passo rosso, e copia le ultime righe del log.
- **Scaricare gli artefatti di una build qualsiasi** (non solo delle release): indica sempre
  l'ID dell'esecuzione, altrimenti gh scarica gli artefatti di tutte le esecuzioni con quel
  nome nella stessa cartella e si ferma con "file exists".

      [host] gh run list -R botfly7019/MFX90 -L 5
      [host] gh run download <ID> -R botfly7019/MFX90 -n MFX90-windows-x64 -D MFX90-windows-x64

- **Regola assoluta**: mai la ROM, mai dati derivati dalla ROM nel repository (vale anche per
  le Issue: se un tester allega una ROM, cancella subito l'allegato o la Issue).

---------------------------------------------------------------------------------------------
## D. Messaggio pronto per i tester

    Ciao, ti va di provare in anteprima MFX90? E' un plugin gratuito e open source (VST3 +
    programma standalone, Windows e Linux) che ricrea un multieffetto digitale da rack del 1985:
    riverberi, delay, chorus, flanger, pitch shifter, gate, compressore.

    Download e istruzioni:
    https://github.com/botfly7019/MFX90/releases/tag/v0.9.0-beta.1
    (scarica lo zip del tuo sistema da "Assets"; dentro c'e' GUIDA_TESTER.md con installazione,
    cosa provare e come segnalare)

    E' una beta: cerco proprio i problemi, anche piccoli. Le segnalazioni mandale a
    botfly7019@gmail.com (o con una Issue su GitHub, se hai un account). Grazie!
