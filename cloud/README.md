# EMS cloudbeheer voor v1.3.2

De integratie is gemaakt voor `jjager86/EMS_BACKENDv2`, branch `EMSv3`, commit `2196a38`. Controleer bij een afwijkende productieversie eerst de routes, middleware en de verwerking van `DeviceController::update()`. De bestaande API blijft bruikbaar zolang de server de nieuwe velden negeert.

## Installatie

Voer dit uit in een schone backend-checkout met PHP 8. Geef de absolute locatie van deze map op.

```sh
CLOUD=/pad/naar/EMS/cloud
git apply --check "$CLOUD/EMSv3.patch"
git apply "$CLOUD/EMSv3.patch"
cp "$CLOUD/app/Support/ControllerMonitor.php" app/Support/
cp "$CLOUD/app/Controllers/FirmwareController.php" app/Controllers/
composer dump-autoload
```

Stel `EMS_MANAGEMENT_DIR` in op een bestaande privémap buiten de webroot. Geef de PHP-service lees- en schrijfrechten voor de statusbestanden en gebruik dezelfde permanente opslag voor alle API-instanties. Laat alleen een vertrouwde releasebeheerder firmwarebestanden plaatsen. Een firmwarebestand bevat apparaatinstellingen en geheimen. Bewaar het buiten Git en publieke downloadmappen.

Laat de proxy `X-APIKEY`, `X-AUTHTOKEN` en `X-Firmware-*` doorgeven. Schakel caching, compressie en chunked transfer voor `GET /api/firmware` uit en behoud Content-Length. Scherm headers af in logs. Controleer ook bestaande logging van apparaatheaders in DeviceController.

## Monitoren en bijwerken

De ESP32 voegt `monitor` toe aan `POST /api/update`. Bij normale werking volgt ongeveer elke minuut een meting. Een SOC-wijziging kan dit versnellen. Alleen de laatste meting wordt bewaard, zonder ruwe logs. De server markeert de controller na 180 seconden zonder meting als offline. `fresh` beschrijft de meetgegevens en `requested_w` het gevraagde batterijvermogen. Dit is geen Modbus-bevestiging.

Gebruik het controller-ID uit het portaal en een admin- of superadmin-JWT. Het Modbus-adres is geen controller-ID.

```sh
URL="https://ems.ef-it.nl/api/admin/controllers/$ID/management"
curl -fsS -H "Authorization: Bearer $JWT" "$URL"
```

Controleer de gemelde `target` en `elf`. Bouw een nieuwe versie voor dat apparaat. Gebruik het bestand `firmware.bin` uit de juiste PlatformIO-omgeving. Plaats dat via het beveiligde releaseproces op de server. Gebruik op de server de volgende opdrachten met de juiste variabelen.

```sh
SHA=$(sha256sum "$BIN" | cut -d' ' -f1)
install -m 0640 -g "$PHP_GROUP" "$BIN" "$EMS_MANAGEMENT_DIR/$ID-$SHA.bin"
curl -fsS -H "Authorization: Bearer $JWT" -H "Content-Type: application/json" \
  -d "{\"sha256\":\"$SHA\"}" "$URL"
```

Een opdracht verloopt na één uur. Bij `firmware_pending: true` vraagt de ESP32 via een aparte HTTPS-verbinding de geautoriseerde binary op. De download controleert de vaste host, ISRG Root X2, de apparaatcredentials, de bronbuild, het doeltype, de grootte, de nieuwe ELF-ID en de SHA-256. Er is geen aparte offline handtekening. De beheerder en de releaseserver moeten vertrouwd zijn. Bij een CA-wijziging moet de truststore op tijd worden bijgewerkt.

De ESP32 schrijft alleen naar de inactieve OTA-partitie. Na verificatie volgt een herstart die de regeling tijdelijk onderbreekt. Plan dit in een onderhoudsvenster. Een automatische rollback na een mislukte boot is niet geïmplementeerd. Houd COM3 beschikbaar voor herstel.

Lees dezelfde URL opnieuw. `state` wordt `installed` zodra de nieuwe ELF-ID terugkomt. Bij een fout staat de oorzaak in `monitor.ota`. Een volgende poging kan na vijf minuten plaatsvinden. Met DELETE annuleer je een nog niet opgehaalde opdracht. Een gestarte download kan daarmee niet worden gestopt.

```sh
curl -fsS -X DELETE -H "Authorization: Bearer $JWT" "$URL"
```

## Lokale controle

De velden `heap` en `min_heap` geven het actuele en laagste vrije geheugen in bytes sinds de start. `reset` bevat de numerieke waarde van ESP-IDF `esp_reset_reason()`. Controleer bij onverwacht dalende uptime ook de seriële log.

Voer de tests uit met PHP CLI inclusief ctype. De routetest gebruikt testaccounts in het geheugen. Met `--download` schrijft hij de binary naar standaarduitvoer voor vergelijking.

```sh
pio run -e espwroom32 -e espwroom32-deye
php cloud/test.php
php cloud/test-access.php
php cloud/test-access.php --download | cmp - .pio/build/espwroom32/firmware.bin
```

De tests gebruiken tijdelijke opslag en de twee lokale binaries. Controleer na installatie op een testserver ook de JWT-rechten, het doorgeven van headers en het ophalen van de binary met een testcontroller. De ESP32 toont hetzelfde monitorobject lokaal via de met een wachtwoord afgeschermde route `/api/debug`. Telnet op poort 23 en lokale HTTP zijn onversleuteld en horen uitsluitend op het vertrouwde LAN.
