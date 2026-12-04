"""Showcase fake Home Assistant: made-up home for designer screenshots."""
import sys, importlib.util
spec = importlib.util.spec_from_file_location("fake_ha", sys.argv[2]); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
def e(eid, state, name, **attrs):
    attrs["friendly_name"] = name; m.STATES[eid] = {"entity_id": eid, "state": state, "attributes": attrs}
m.STATES.clear()
e("sensor.solar_power", "4210", "Solar Power", unit_of_measurement="W")
e("sensor.solar_today", "18.6", "Solar Today", unit_of_measurement="kWh")
e("lock.front_door", "locked", "Front Door")
e("lock.back_door", "unlocked", "Back Door")
e("cover.garage_door", "closed", "Garage Door", device_class="garage")
e("light.porch", "off", "Porch Light")
e("light.hallway", "off", "Hallway")
e("light.reading_lamp", "on", "Reading Lamp")
e("light.kitchen", "off", "Kitchen")
e("weather.home", "partlycloudy", "Home", temperature=61, temperature_unit="°F")
e("climate.hallway", "heat", "Hallway Thermostat", current_temperature=68, temperature=69, hvac_action="heating", current_humidity=41)
e("media_player.living_room", "playing", "Living Room Speaker")
m.CALLS_LOG = None
from http.server import ThreadingHTTPServer
ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), m.Handler).serve_forever()
