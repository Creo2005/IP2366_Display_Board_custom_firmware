"""Updates the display board of the IP2366 powerbank over Wi-Fi: a file from the browser, checked, then written through the ESP.

The update mode of the ESP is switched on only for the time of writing.
"""
from __future__ import annotations

import asyncio
import json
import logging
from pathlib import Path
import time

from homeassistant.components.http import HomeAssistantView
from homeassistant.util import dt as dt_util

from . import puya_ota as ota

_LOG = logging.getLogger(__name__)
DOMAIN = "ip2366_powerbank"

STATUS = "sensor.ip2366_display_firmware"
SWITCH = "switch.ip2366_powerbank_display_update_mode"
ADDRESS = "sensor.ip2366_powerbank_ip_address"
LINK = "binary_sensor.ip2366_powerbank_display_link"
PORT = 2366
NOTHING = (None, "", "unknown", "unavailable")


class Updater:
    def __init__(self, hass):
        self.hass = hass
        self.dir = Path(hass.config.path(DOMAIN))
        self.data = None
        self.version = None
        self.busy = False
        self.failed = False
        self.text = "Вибери файл прошивки"
        self.percent = None
        self.last = None

    # files, in the executor

    def load(self):
        self.dir.mkdir(parents=True, exist_ok=True)
        try:
            self.last = json.loads((self.dir / "last.json").read_text(encoding="utf-8"))
        except (OSError, ValueError):
            self.last = None

    def remember(self):
        self.last = {"version": self.version, "time": dt_util.now().strftime("%d.%m.%Y %H:%M")}
        (self.dir / "last.json").write_text(json.dumps(self.last), encoding="utf-8")

    # state for the card

    def show(self, text=None, percent=None):
        if text is not None:
            self.text = text[:1].upper() + text[1:]
        self.percent = percent
        self.hass.states.async_set(STATUS, self.text[:250], {
            "friendly_name": "Прошивка дисплея повербанка", "icon": "mdi:chip",
            "busy": self.busy, "failed": self.failed, "percent": self.percent, "version": self.version,
            "last_version": (self.last or {}).get("version"), "last_time": (self.last or {}).get("time")})

    def take(self, raw):
        ota.check_image(raw)
        version = ota.version(raw)
        if version is None:
            raise ota.Error("це не прошивка дисплея повербанка")
        self.data, self.version, self.failed = raw, version, False
        self.show(f"Файл перевірено, версія {version}")

    # writing

    def state(self, entity):
        s = self.hass.states.get(entity)
        return None if s is None or s.state in NOTHING else s.state

    async def update_mode(self, on):
        await self.hass.services.async_call("switch", "turn_on" if on else "turn_off", {"entity_id": SWITCH}, blocking=True)

    def write(self, host, say):
        until = time.monotonic() + 10
        while True:                      # the ESP opens the port a moment after the switch
            try:
                link = ota.Link(host, PORT)
                break
            except ota.Error:
                if time.monotonic() > until:
                    raise
                time.sleep(0.5)
        try:
            ota.connect(link)
            ota.flash(link, self.data, say, str(self.dir / "settings-last.bin"))
            ota.start(link)
        finally:
            link.s.close()

    async def run(self):
        def say(text, percent=None):
            self.hass.loop.call_soon_threadsafe(self.show, text, percent)

        switched = False
        try:
            host = self.state(ADDRESS)
            if host is None or self.state(SWITCH) is None:
                raise ota.Error("повербанк не на зв'язку з HA, нічого не змінено")
            self.show("Вмикаю режим оновлення")
            switched = True
            await self.update_mode(True)
            for attempt in (1, 2):
                try:
                    await self.hass.async_add_executor_job(self.write, host, say)
                    break
                except (ota.Error, OSError) as exc:
                    _LOG.warning("Attempt %d: %s", attempt, exc)
                    if attempt == 2:
                        raise
                    self.show("Збій, пробую ще раз")
                    await asyncio.sleep(2)
            await self.hass.async_add_executor_job(self.remember)
            await self.update_mode(False)
            switched = False
            self.show("Записано, чекаю на дисплей")
            for _ in range(30):
                if self.state(LINK) == "on":
                    break
                await asyncio.sleep(1)
            else:
                raise ota.Error("записано й перевірено, але дисплей не відповідає")
            self.busy = False
            self.show(f"Готово, працює версія {self.version}")
        except Exception as exc:  # noqa: BLE001 the card has to show any failure
            if not isinstance(exc, (ota.Error, OSError)):
                _LOG.exception("Update failed")
            self.failed = True
            self.busy = False
            self.show(f"Не вийшло: {exc}. Можна запустити ще раз")
        finally:
            self.busy = False
            if switched:
                try:
                    await self.update_mode(False)
                except Exception as exc:  # noqa: BLE001 it also switches off by itself in 15 min
                    _LOG.warning("Update mode is still on: %s", exc)


class Base(HomeAssistantView):
    def __init__(self, updater):
        self.updater = updater

    def refuse(self, request):
        user = request.get("hass_user")
        if user is None or not user.is_admin:
            return self.json_message("Потрібні права адміністратора", 403)
        if self.updater.busy:
            return self.json_message("Дисплей зараз оновлюється, дочекайся кінця", 409)
        return None


class Upload(Base):
    url = "/api/ip2366_powerbank/firmware"
    name = "api:ip2366_powerbank:firmware"

    async def post(self, request):
        if (no := self.refuse(request)) is not None:
            return no
        if not 0 < (request.content_length or 0) <= ota.SETTINGS:
            return self.json_message("Це не прошивка дисплея повербанка: не той розмір", 400)
        raw = await request.read()
        if self.updater.busy:
            return self.json_message("Дисплей зараз оновлюється, дочекайся кінця", 409)
        try:
            self.updater.take(raw)
        except ota.Error as exc:
            return self.json_message(f"Файл не підходить: {exc}", 400)
        return self.json({"version": self.updater.version})


class Start(Base):
    url = "/api/ip2366_powerbank/update"
    name = "api:ip2366_powerbank:update"

    async def post(self, request):
        if (no := self.refuse(request)) is not None:
            return no
        u = self.updater
        if u.data is None:
            return self.json_message("Спершу вибери файл", 400)
        u.busy, u.failed = True, False
        u.show("Починаю")
        u.hass.async_create_background_task(u.run(), "ip2366 display update")
        return self.json({"version": u.version})


async def async_setup(hass, config):
    updater = Updater(hass)
    await hass.async_add_executor_job(updater.load)
    updater.show()
    hass.http.register_view(Upload(updater))
    hass.http.register_view(Start(updater))
    return True
