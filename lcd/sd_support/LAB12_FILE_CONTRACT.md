# Lab 1_2 — convention de fichiers pour le projet LCD/Image

Chaque pression sur SAVE crée un identifiant commun :

    YYYYMMDD_HHMMSS

Exemple :

    20260925_223117

Fichiers produits sur le MCU / carte SD
---------------------------------------

1. Image originale
   20260925_223117_raw.bmp

2. Sobel calculé sur le MCU
   20260925_223117_sobel.bmp

3. Statistiques calculées sur le MCU
   20260925_223117_stats.csv

Format recommandé :

metric,value
min,0.000000
max,1.000000
mean,0.923125
median,1.000000
mode,1.000000
variance,0.070973
stddev,0.266407

4. Métriques de quantification MCU
   20260925_223117_quant_metrics.csv

Format :

bits,rmse,max_abs_error,snr_db,stored_bytes
16,0.000010,0.000031,98.0,134400
8,0.004200,0.007812,52.0,67200
4,0.067000,0.125000,28.0,33600

5. Données quantifiées (binaire)
   20260925_223117_q16.bin
   20260925_223117_q8.bin
   20260925_223117_q4.bin

Pour q4, empaqueter 2 pixels par octet pour démontrer le gain mémoire.

6. FFT spatiale MCU
   Pour une image, le texte du labo parlant de "sampling rate en Hz"
   ne correspond pas directement au capteur image. La convention proposée est :
   - ligne centrale de l'image
   - N = 256 pixels
   - fréquence spatiale en cycles/pixel

   20260925_223117_fft_raw.txt
   Première ligne :
       sample_count=256,sample_spacing_px=1

   Puis :
       index,value
       0,1.0
       1,1.0
       ...

   20260925_223117_fft_mcu.txt
   Format :
       bin,freq,magnitude
       0,0.000000,12.34
       1,0.003906,4.56
       ...

Traitements PC
--------------
- Canny : calculé depuis *_raw.bmp avec OpenCV.
- FFT NumPy : calculée depuis la même ligne centrale et comparée à *_fft_mcu.txt.
- Les résultats PC n'ont pas besoin d'être écrits sur la SD.

Remarque importante sur la quantification
-----------------------------------------
Le buffer actuel du dessin contient seulement 0/1. Une quantification directe
de 0/1 donne très peu ou pas d'erreur. Pour rester compatible avec la partie Q15
du labo, convertir d'abord l'image en niveaux de gris :
    dessin noir -> 0
    fond blanc  -> 255
puis normaliser vers [-1, 1].

Ainsi :
    x = gray / 127.5 - 1.0

Pour b bits signés :
    scale = 2^(b-1)
    q = round(x * scale)
    q est clampé dans [-scale, scale-1]
    dq = q / scale

Cela correspond notamment à Q15 pour 16 bits.
