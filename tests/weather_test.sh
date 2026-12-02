#!/bin/bash
# kinetic-wall-weather against canned answers (a stand-in curl; no network): where the
# place comes from (Omarchy's coordinates, its name looked up, or geo.omarchy.org),
# how weather codes and rain become clouds, rain and thunder, and that a failed or
# strange answer leaves the last reading alone.
set -euo pipefail
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "weather test: $*" >&2; exit 1; }
export XDG_STATE_HOME=$T/state
mkdir -p "$T/bin" "$T/state/omarchy/settings"
# The stand-in answers by host; $T/answer is Open-Meteo's, $T/log lists every request.
cat > "$T/bin/curl" <<SH
#!/bin/bash
url=\${@: -1}
echo "\$url" >> "$T/log"
case \$url in
  https://geo.omarchy.org/) echo '{"name": "Here", "latitude": 40.5, "longitude": -111.9}' ;;
  https://geocoding-api.open-meteo.com/*) echo '{"results": [{"latitude": 51.5, "longitude": -0.12}]}' ;;
  https://api.open-meteo.com/*) [[ -f $T/answer ]] && cat "$T/answer" || exit 22 ;;
  *) exit 6 ;;
esac
SH
chmod +x "$T/bin/curl"
export PATH=$T/bin:$PATH
w() { modules/wall/integration/weather 2>/dev/null; }
out=$T/state/kinetic/wall/weather.json
answer() { echo "{\"current\": {\"cloud_cover\": $1, \"precipitation\": $2, \"weather_code\": $3}}" > "$T/answer"; }
full() { echo '{"current": {"cloud_cover": 80, "precipitation": 0.4, "weather_code": 71, "wind_speed_10m": 30, "temperature_2m": -3.5},
  "daily": {"sunrise": ["2026-12-01T07:32"], "sunset": ["2026-12-01T17:01"]}}' > "$T/answer"; }

# no place set: geo.omarchy.org's, and its coordinates go to Open-Meteo
answer 35 0 2
[[ $(w) == '{"clouds":0.35,"rain":0,"thunder":0,"code":2}' ]] || fail "partly cloudy: $(cat "$out")"
grep -q 'latitude=40.5&longitude=-111.9' "$T/log" || fail "geo.omarchy.org's place was not used"
# Omarchy's coordinates win, without asking anyone where we are
: > "$T/log"
echo '{"name": "Malibu", "latitude": 34.03, "longitude": -118.78}' > "$T/state/omarchy/settings/weather.json"
w >/dev/null
grep -q 'latitude=34.03&longitude=-118.78' "$T/log" && ! grep -q geo.omarchy.org "$T/log" || fail "Omarchy's coordinates: $(cat "$T/log")"
# a name alone is looked up
: > "$T/log"
echo '{"name": "London"}' > "$T/state/omarchy/settings/weather.json"
w >/dev/null
grep -q 'geocoding-api.open-meteo.com.*name=London' "$T/log" && grep -q 'latitude=51.5&longitude=-0.12' "$T/log" || fail "a name: $(cat "$T/log")"
# codes and what fell
answer 100 0.2 63; w >/dev/null; [[ $(jq -c '[.clouds, .rain, .thunder]' "$out") == '[1,0.65,0]' ]] || fail "moderate rain: $(cat "$out")"
answer 90 9 61; w >/dev/null; [[ $(jq -c '[.rain, .thunder]' "$out") == '[1,0]' ]] || fail "a downpour by what fell: $(cat "$out")"
answer 100 3 95; w >/dev/null; [[ $(jq -c '[.rain, .thunder]' "$out") == '[0.85,1]' ]] || fail "thunderstorm: $(cat "$out")"
answer 20 0 45; w >/dev/null; [[ $(jq -c '.clouds' "$out") == 1 ]] || fail "fog is cloud: $(cat "$out")"
[[ $(jq -c 'has("sunrise") or has("wind")' "$out") == false ]] || fail "made up a sunrise or wind: $(cat "$out")"
# the rest of a full answer: sunrise and sunset in local hours, wind, temperature (snow here)
full; w >/dev/null; [[ $(jq -c '[.rain, .sunrise, .sunset, .wind, .temperature]' "$out") == '[0.3,7.53,17.02,0.5,-3.5]' ]] \
  || fail "a full answer: $(cat "$out")"
grep -q 'daily=sunrise,sunset&timezone=auto' "$T/log" || fail "sunrise and sunset were not asked for"
# no answer, or a strange one: the last reading stays, and it says so
before=$(cat "$out")
rm -f "$T/answer"; w && fail "succeeded without an answer"
echo '{"error": true}' > "$T/answer"; w && fail "took an answer with no current weather"
echo '<html>' > "$T/answer"; w && fail "took an answer that is not JSON"
[[ $(cat "$out") == "$before" ]] || fail "a failed reading changed the last one"
[[ -z $(find "$T/state/kinetic/wall" -name 'weather.json.*' -o -name 'place.json.*') ]] || fail "a temporary file was left behind"
# the place it was for, for the engine's sun (the last run looked London up)
[[ $(jq -c '[.latitude, .longitude]' "$T/state/kinetic/wall/place.json") == '[51.5,-0.12]' ]] || fail "place.json: $(cat "$T/state/kinetic/wall/place.json")"
# --place: the place alone, never the weather
rm -f "$T/state/omarchy/settings/weather.json" "$T/state/kinetic/wall/place.json"; : > "$T/log"
[[ $(modules/wall/integration/weather --place 2>/dev/null) == '{"latitude":40.5,"longitude":-111.9}' ]] || fail "--place: $(cat "$T/log")"
! grep -q api.open-meteo.com "$T/log" || fail "--place asked for the weather"
[[ $(cat "$out") == "$before" ]] || fail "--place changed the weather reading"
echo "weather: the place (Omarchy's, looked up, or found), codes into clouds, rain and thunder, sunrise, sunset, wind and temperature, failures leave the last reading; the place alone with --place"
