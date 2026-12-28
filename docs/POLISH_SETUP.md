# Konfiguracja Local Desk AI po polsku

Ten poradnik pokazuje najprostszy sposób uruchomienia panelu z polskimi odpowiedziami i polskim rozpoznawaniem mowy. Synteza polskiego głosu jest opcjonalna i wymaga modelu TTS, który rzeczywiście obsługuje język polski.

## Co działa po polsku

Panel obsługuje trzy niezależne elementy:

1. **Odpowiedzi tekstowe po polsku**. Odpowiada za nie model czatu.
2. **Rozpoznawanie polskiej mowy**. Odpowiada za nie model STT.
3. **Odczytywanie odpowiedzi po polsku**. Odpowiada za nie model TTS.

Możesz używać tylko dwóch pierwszych elementów. Brak polskiego TTS nie blokuje czatu ani rozpoznawania mowy.

## Zalecana kolejność

Najpierw uruchom czat tekstowy. Następnie dodaj rozpoznawanie mowy. Syntezę głosu konfiguruj na końcu. Dzięki temu łatwo ustalisz, który element powoduje problem.

## 1. Uruchom LocalAI w Dockerze

Zainstaluj Docker Desktop albo Docker Engine z wtyczką Compose. Następnie wykonaj:

```bash
mkdir localai
cd localai
curl -fsSL https://localai.io/install/docker-compose.yaml -o docker-compose.yaml
docker compose up -d
```

Otwórz na komputerze z LocalAI:

```text
http://localhost:8080
```

Z innego urządzenia użyj prywatnego adresu IP serwera, na przykład:

```text
http://192.168.1.20:8080
```

Nie wpisuj `localhost` ani `127.0.0.1` w panelu. Dla ESP32 oznaczałyby one sam panel, a nie komputer z LocalAI.

## 2. Dobierz obraz do sprzętu

Oficjalny plik Compose uruchamia domyślnie wariant CPU. Dla karty graficznej wybierz odpowiedni oficjalny obraz i włącz blok urządzenia opisany w dokumentacji LocalAI.

| Sprzęt | Oficjalny obraz |
|---|---|
| CPU | `localai/localai:latest` |
| NVIDIA CUDA 12 | `localai/localai:latest-gpu-nvidia-cuda-12` |
| NVIDIA CUDA 13 | `localai/localai:latest-gpu-nvidia-cuda-13` |
| AMD ROCm | `localai/localai:latest-gpu-hipblas` |
| Intel GPU | `localai/localai:latest-gpu-intel` |
| Vulkan | `localai/localai:latest-gpu-vulkan` |

Na początek wygodny jest tag `latest`. Po uruchomieniu stabilnej konfiguracji warto przypiąć przetestowaną wersję obrazu albo digest.

## 3. Zainstaluj model czatu

W interfejsie LocalAI otwórz **Models** i zainstaluj model, który potrafi odpowiadać po polsku. Przykład używany w projekcie:

```text
gemma-4-e2b-it-qat-q4_0
```

To tylko punkt startowy. Możesz wybrać inny model dopasowany do pamięci RAM i VRAM serwera.

Sprawdź dokładny identyfikator:

```bash
curl http://localhost:8080/v1/models
```

W panelu przejdź do **Settings > Models** i wpisz identyczny identyfikator w polu **Chat model**.

Następnie w **Settings > Voice** ustaw:

```text
Reply language: Polish
```

Na tym etapie wyłącz odczytywanie odpowiedzi. Wpisz pytanie z klawiatury ekranowej i sprawdź, czy odpowiedź pojawia się po polsku.

## 4. Dodaj polskie rozpoznawanie mowy

Zainstaluj model STT obsługujący język polski. Przykładowy identyfikator:

```text
whisper-1
```

Wpisz go w **Settings > Models > STT model**.

Gdy w panelu wybrany jest język polski, firmware wysyła do endpointu transkrypcji kod języka `pl`. To ogranicza zgadywanie języka przez model i zwykle pomaga przy krótkich nagraniach.

Test z serwera:

```bash
curl http://localhost:8080/v1/audio/transcriptions \
  -F "model=whisper-1" \
  -F "language=pl" \
  -F "response_format=json" \
  -F "file=@probka.wav"
```

Jeżeli test z plikiem działa, a panel nadal nie rozpoznaje mowy, sprawdź profil mikrofonu, poziom sygnału, sieć i logi LocalAI.

## 5. Polski głos TTS

Domyślny przykład `pocket-tts` z głosem `alba` jest prostą ścieżką dla języka angielskiego. Nie należy zakładać, że zapewni poprawną polską wymowę.

Dla języka polskiego wybierz model lub konfigurację TTS, która jawnie obsługuje polski. LocalAI może korzystać między innymi z backendów TTS oraz własnych konfiguracji modeli. Jedną z lekkich opcji jest Piper z polskim głosem, jeżeli wybrana wersja LocalAI i obraz zawierają odpowiedni backend.

Przykładowe nazwy polskich głosów Piper można znaleźć w [katalogu próbek Piper](https://rhasspy.github.io/piper-samples/), na przykład rodzina `pl_PL`. Dla wybranego głosu zwykle potrzebne są oba pliki:

- model `.onnx`;
- odpowiadający mu plik `.onnx.json`.

Umieść model w trwałym katalogu modeli LocalAI i utwórz konfigurację zgodną z aktualną dokumentacją backendu Piper. Dokładna procedura zależy od wersji LocalAI, dlatego przed pobraniem dużych plików sprawdź aktualną sekcję [Text to Audio / Piper w dokumentacji LocalAI](https://localai.io/docs/models/capabilities/audio/text-to-audio/).

Po instalacji:

1. sprawdź identyfikator przez `GET /v1/models`;
2. wpisz go w **Settings > Models > TTS model**;
3. pozostaw **TTS voice** puste, gdy konfiguracja modelu ma głos domyślny, albo wpisz nazwę wymaganą przez dany backend;
4. włącz spoken replies;
5. przetestuj krótkie zdanie.

Firmware wysyła `language=pl` do endpointu TTS, gdy wybrano język polski. Sam parametr nie doda jednak obsługi języka do modelu, który jej nie ma.

Przykładowy test:

```bash
curl http://localhost:8080/v1/audio/speech \
  -H "Content-Type: application/json" \
  -d '{
    "model": "TWOJ_POLSKI_MODEL_TTS",
    "input": "Dzień dobry, lokalny asystent jest gotowy.",
    "language": "pl",
    "response_format": "wav"
  }' \
  --output odpowiedz.wav
```

Jeżeli backend wymaga pola `voice`, dodaj je do testu i wpisz tę samą wartość w panelu.

## 6. Ustawienia panelu

Przykładowa konfiguracja:

```text
LocalAI host: 192.168.1.20
LocalAI port: 8080
Chat model: dokładny identyfikator modelu czatu
STT model: whisper-1
TTS model: dokładny identyfikator polskiego modelu TTS
TTS voice: opcjonalne, zależne od backendu
Reply language: Polish
Spoken replies: włącz dopiero po poprawnym teście TTS
```

Po zapisaniu użyj **Health**. Kontrola sprawdza połączenie z API i obecność identyfikatorów modeli na liście `/v1/models`, a nie generowanie odpowiedzi. Stan Check oznacza między innymi brak modelu lub błąd czatu przy działającym API.

## 7. Tryb Auto

W trybie **Auto** model czatu ma odpowiadać w języku pytania. Dla krótkich nagrań automatyczne rozpoznanie języka może być mniej przewidywalne. Gdy panel ma być używany głównie po polsku, wybierz jawnie **Polish**.

## 8. Najczęstsze problemy

### Odpowiedź tekstowa jest po angielsku

- sprawdź, czy wybrano **Polish**;
- upewnij się, że model czatu obsługuje polski;
- sprawdź, czy identyfikator modelu jest poprawny;
- uruchom test czatu bez STT i TTS.

### Serwer działa, ale model nie zwraca odpowiedzi

- skopiuj dokładny identyfikator modelu z `/v1/models`, nie tylko nazwę wyświetlaną w interfejsie LocalAI;
- sprawdź wywołanie czatu opisane w [LOCALAI_DOCKER_SETUP.md](LOCALAI_DOCKER_SETUP.md#localai-is-online-but-chat-returns-no-answer);
- puste `choices[0].message.content` z `finish_reason: length` może oznaczać wyczerpanie budżetu tokenów podczas rozumowania;
- od wersji 0.6.5 panel prosi o wyłączenie rozumowania przez `metadata.enable_thinking`, zwiększa limit do 768 tokenów i w uzasadnionych przypadkach ponawia raz z limitem 1536;
- jeśli nadal brak odpowiedzi, sprawdź logi LocalAI lub przetestuj inny model instrukcyjny. Wyłączenie rozumowania w konfiguracji całego modelu ma wpływ także na inne urządzenia korzystające z tego modelu.

### Transkrypcja jest błędna

- sprawdź działanie `whisper-1` bezpośrednio przez API;
- użyj wybranego języka **Polish**, a nie **Auto**;
- mów po sygnale i blisko mikrofonu;
- sprawdź właściwy wariant firmware dla profilu mikrofonu.

### Tekst jest poprawny, ale polski głos brzmi źle

Najczęściej używany model TTS nie obsługuje polskiego albo otrzymał niewłaściwy głos. Wyłącz spoken replies i zmień model TTS na konfigurację z jawną obsługą `pl` lub `pl_PL`.

### Chat działa, ale TTS zwraca błąd

- sprawdź model TTS osobnym wywołaniem `curl`;
- sprawdź logi `docker compose logs -f`;
- usuń wartość **TTS voice**, jeżeli model ma głos domyślny;
- dodaj właściwą nazwę głosu, jeżeli backend jej wymaga;
- upewnij się, że odpowiedź API jest plikiem WAV obsługiwanym przez panel.

## 9. Bezpieczeństwo sieci

LocalAI powinno działać w zaufanej sieci LAN albo wydzielonym VLAN-ie. Ogranicz port `8080` firewallem i nie wystawiaj go bezpośrednio do internetu. Klucz API kontroluje dostęp, ale nie szyfruje komunikacji HTTP.

Sieć gościnna z izolacją klientów może blokować połączenie panelu z serwerem, nawet gdy oba urządzenia mają dostęp do internetu.

## 10. Minimalna konfiguracja bez TTS

Najprostszy stabilny wariant po polsku to:

```text
Chat model: model obsługujący polski
STT model: whisper-1
Reply language: Polish
Spoken replies: Off
```

Panel odpowiada wtedy tekstem po polsku i pozwala zadawać pytania głosem, ale nie odczytuje odpowiedzi. TTS możesz dodać później bez zmiany firmware.
