# Sample Forge sul Push 2

Con il Push 2 collegato e LED CONTROLLER acceso, Sample Forge mette il Push in modalità User e lo usa come pannello: display, pad, tasti, rotativi e striscia. Ableton Live deve essere chiuso. Se Live è aperto si tiene il display e la porta, e il Push resta suo.

I numeri dei controlli vengono dalla mappa ufficiale di Ableton (`Push2-map.json` in github.com/Ableton/push-interface).

## Pad

| Righe (dal basso) | Note | Cosa fanno |
|---|---|---|
| 1-5 | 36-75 | I 40 campioni: banco 1 in basso, banco 5 in alto. Suonano con la forza del colpo. Il pad suonato diventa il pad scelto. |
| 6-7 | 76-91 | I 16 passi della battuta mostrata per il pad scelto. Riga 6 = passi 1-8, riga 7 = passi 9-16. Blu acceso, verde dove suona. |
| 8 | 92-96 | Banchi 1-5 |
| 8 | 98, 99 | Battuta precedente e successiva |

Tenendo premuto **Select** il pad diventa il pad scelto senza suonare. Tenendo premuto **Delete** e toccando un pad si cancellano i suoi passi. Delete più un tasto banco cancella la sequenza del banco.

## Display

In alto le cinque pagine, sopra ai tasti che le aprono. Poi il brano (o il messaggio dell'ultimo comando), il BPM, la tonalità, il banco e il nome del pad scelto, con i LED di PLAY, REC, METRO, ACCENT e SHIFT e i 16 passi della battuta. In mezzo gli otto valori dei rotativi, ognuno sotto il suo rotativo. In fondo i nomi dei tasti sotto il display.

## Tasti sopra il display (102-106): le pagine

| Pagina | Rotativi 1-8 | Tasti sotto il display 1-8 |
|---|---|---|
| BANCO | volume, intonazione, attacco, decay, sustain, rilascio, modo, choke | banco 1-5, modo, choke, valori di base |
| SEQUENZA | BPM, swing, battute, quantizzazione, metronomo, battuta mostrata, pad dei passi | play, rec, stop, metronomo, mute banco, cancella pad, cancella banco, cancella tutto (con Shift) |
| MIX | volume dei banchi 1-5, -, -, volume generale | mute 1-5, -, -, PANIC |
| BRANO | punto d'ascolto, nuovo BPM | ascolta, carica, brano di prova, BPM /2, BPM x2, riaffetta al nuovo BPM |
| ESPORTA | bit, copia 432 Hz, stem, loop della sequenza | 16/24 bit, 432 Hz, stem, loop, -, -, -, esporta |

ESPORTA salva lo zip sul Desktop con il nome del brano. CARICA apre la scelta del file nella finestra di Sample Forge, che quindi deve essere aperta.

## Rotativi fuori fila

| Rotativo | Lavoro |
|---|---|
| Tempo (primo a sinistra) | BPM della sequenza |
| Swing (secondo a sinistra) | Swing |
| Master (a destra) | Volume generale |

Con Shift premuto tutti i rotativi vanno quattro volte più piano.

## Striscia

Sposta il punto d'ascolto del brano: in basso l'inizio, in alto la fine.

## Gli altri tasti

| Tasto | Lavoro |
|---|---|
| Play | Parte e si ferma la sequenza |
| Record | Registra (e fa partire) |
| Stop Clip | Ferma sequenza e ascolto |
| Metronome | Metronomo |
| Tap Tempo | BPM dal tocco (due o più colpi) |
| Undo | Annulla l'ultima modifica ai passi; premuto di nuovo la rifà |
| Delete | Con un pad o un banco cancella i passi; Shift + Delete cancella i passi del pad scelto |
| Mute, Solo | Muta il banco mostrato, lo isola dagli altri (di nuovo Solo per tornare) |
| Su, Giù | Banco successivo, precedente |
| Sinistra, Destra | Battuta mostrata nelle righe 6-7 |
| Page sinistra, destra | Pagina precedente, successiva |
| Octave su, giù | Intonazione del banco +12, -12 semitoni |
| Accent | Pad sempre al massimo, senza forza del colpo |
| Double Loop | Raddoppia le battute copiando la sequenza |
| Fixed Length | 1, 2 o 4 battute |
| Quantize | Quantizzazione 1/16, 1/8, 1/4 |
| Colonna a destra dei pad | 1/16, 1/8, 1/4 (le terzine e 1/32 non ci sono nel sequencer, restano spente) |
| Duplicate | Copia la battuta mostrata in tutte le battute del banco |
| New | Svuota la sequenza del banco |
| Automate | Ferma tutti i pad (anche quelli in latch) |
| Convert | Riaffetta al nuovo BPM |
| Browse, Add Track | Carica un brano |
| Add Device | Brano di prova |
| Device, Note | Pagina BANCO |
| Clip, Session | Pagina SEQUENZA |
| Mix | Pagina MIX |
| Master | Pagina BRANO |
| Setup | Pagina ESPORTA |
| Layout | Banco successivo, girando da 5 a 1 |
| Repeat | Riparte la sequenza |
| Scale | Mostra la tonalità del brano |
| Shift, Select | Modificatori |
| User | Non si tocca: cambia la modalità del Push |

I tasti sopra il display 7 e 8 e il pad 97 non hanno ancora un lavoro.
