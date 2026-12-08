# Sample Forge sul Push 2

Con il Push 2 collegato e LED CONTROLLER acceso, Sample Forge mette il Push in modalità User e lo usa come pannello: display, pad, tasti, rotativi e striscia. Ableton Live deve essere chiuso, oppure va restituito il Push a Sample Forge con il tasto User.

I numeri dei controlli vengono dalla mappa ufficiale di Ableton (`Push2-map.json` in github.com/Ableton/push-interface). Il manuale completo per chi suona è nell'artifact "Sample Forge sul Push 2 · Manuale dei comandi".

## Avvio e uscita

All'avvio il display mostra il logo MBStudio91 con un'esplosione di triangoli, poi "PREMI UN PAD PER CONTINUARE". Intanto i pad fanno un'onda nei blu: Sample Forge scrive 16 sfumature nelle voci 1-16 della tavolozza (comando 0x03), dopo averne letto i valori di fabbrica (comando 0x04). Il pad premuto per entrare non suona.

All'uscita, o spegnendo LED CONTROLLER, Sample Forge spegne le luci, rimette la tavolozza di fabbrica, riporta il Push in modalità Live, smette di mandare immagini e azzera la connessione USB del display, perché il Push riparta da solo.

## Pad

| Righe (dal basso) | Note | Cosa fanno |
|---|---|---|
| 1-5 | 36-75 | I 40 campioni: banco 1 in basso, banco 5 in alto. Suonano con la forza del colpo. Il pad suonato diventa il pad scelto. |
| 6-7 | 76-91 | I 16 passi della battuta mostrata per il pad scelto. Riga 6 = passi 1-8, riga 7 = passi 9-16. |
| 8 | 92-99 | Gli 8 comandi della pagina aperta, scritti sul display sopra i tasti dei banchi |

## Tasti sopra la griglia (cc 20-27), uguali in tutte le pagine

1 DRUMS, 2 VOCI, 3 LOOP, 4 ACCORDI, 5 BASSO, < BATTUTA, BATTUTA >, PANIC.

## Tasti sopra il display (cc 102-109)

BANCO, SEQUENZA, MIX, BRANO, ESPORTA (le pagine), ASCOLTA (il brano originale), METRONOMO, AIUTO (promemoria sul display).

## Pagine

| Pagina | Rotativi 1-8 | Riga 8 dei pad |
|---|---|---|
| BANCO | volume, intonazione, attacco, decay, sustain, rilascio, modo, choke | modo, choke, valori base, ottava -, ottava +, mute banco, solo banco, prova pad |
| SEQUENZA | BPM, swing, battute, quantizzazione, metronomo, battuta mostrata, pad dei passi | play, rec, stop, metronomo, mute banco, cancella pad, cancella banco, cancella tutto (con Shift) |
| MIX | volume dei banchi 1-5, -, -, volume generale | mute 1-5, sblocca tutti, metronomo, solo banco |
| BRANO | punto d'ascolto, nuovo BPM | ascolta, carica, brano di prova, BPM /2, BPM x2, riaffetta, dall'inizio, ferma |
| ESPORTA | bit, copia 432 Hz, stem, loop della sequenza | 16/24 bit, 432 Hz, stem, loop, predefinite, solo pad, completo, esporta |

## Gli altri controlli

| Controllo | Lavoro |
|---|---|
| Rotativo Tempo, Swing, Master | BPM, swing, volume generale (con Shift vanno piano) |
| Striscia | Punto d'ascolto del brano |
| Play, Record, Stop Clip, Metronome, Tap Tempo | Trasporto |
| Undo | Annulla (e rifà) l'ultima modifica ai passi |
| Delete | Con un pad o un tasto banco cancella i passi; Shift + Delete: passi del pad scelto |
| Select | Con un pad lo sceglie senza suonarlo |
| Mute, Solo | Banco mostrato |
| Su, Giù / Sinistra, Destra / Page | Banco / battuta / pagina |
| Octave su, giù | Intonazione del banco ±12 |
| Accent | Pad sempre al massimo |
| Double Loop, Fixed Length, Quantize, Duplicate, New | Raddoppia, 1-2-4 battute, quantizzazione, copia battuta, svuota banco |
| Colonna a destra dei pad | Quantizzazione (terzine e 1/32 al valore più vicino) |
| Automate | Ferma tutti i pad |
| Convert | Riaffetta al nuovo BPM |
| Browse, Add Track / Add Device | Carica un brano / brano di prova |
| Device, Note / Clip, Session / Mix / Master / Setup | Pagine BANCO / SEQUENZA / MIX / BRANO / ESPORTA |
| Layout | Banco successivo |
| Repeat | Riparte la sequenza |
| Scale | Mostra la tonalità |
| User | Restituisce il Push ad Ableton Live; premuto di nuovo lo riprende |
