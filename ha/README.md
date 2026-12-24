# Display updates from Home Assistant

[English](#english) | [Українська](#українська)

## English

1. Copy `custom_components/ip2366_powerbank` to `/config/custom_components/`.
2. Add this line to `configuration.yaml`, without indentation:
   ```yaml
   ip2366_powerbank:
   ```
3. Copy `ip2366-firmware.js` to `/config/www/ip2366/` and restart Home Assistant.
4. Settings → Dashboards → ⋮ → Resources: add `/local/ip2366/ip2366-firmware.js` as a JavaScript module.
5. Add a card to a dashboard:
   ```yaml
   type: custom:ip2366-firmware
   ```

Choose `firmware.bin`, then press the update button (`Оновити дисплей`). It takes less than a minute, and the display settings are kept. If the update is interrupted, start it again. Only a Home Assistant administrator can update.

The ESPHome device must be named `IP2366 Powerbank`: the integration looks for its entities by that name.

## Українська

1. Скопіюй `custom_components/ip2366_powerbank` у `/config/custom_components/`.
2. Додай у `configuration.yaml` рядок без відступу:
   ```yaml
   ip2366_powerbank:
   ```
3. Скопіюй `ip2366-firmware.js` у `/config/www/ip2366/` і перезапусти Home Assistant.
4. Налаштування → Панелі керування → ⋮ → Ресурси: додай `/local/ip2366/ip2366-firmware.js`, тип «модуль JavaScript».
5. Додай картку на сторінку:
   ```yaml
   type: custom:ip2366-firmware
   ```

Вибери `firmware.bin` і натисни «Оновити дисплей». Це триває менше хвилини, налаштування дисплея зберігаються. Якщо оновлення обірвалося, запусти його ще раз. Оновлювати може лише адміністратор Home Assistant.

Пристрій ESPHome має називатися `IP2366 Powerbank`: за цією назвою інтеграція шукає його дані.
