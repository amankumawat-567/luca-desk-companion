# Checks setup.html's posixTZ() against the real time zone database, hour by
# hour for this year. Needs node:  python3 timezone_test.py
import datetime, os, pathlib, re, subprocess, time, zoneinfo

html = (pathlib.Path(__file__).parent / "../main/time/setup.html").read_text()
js = re.search(r"function posixTZ\(\)\{.*?\n\}\n", html, re.S).group(0) + "console.log(posixTZ())"
year = datetime.date.today().year
start = int(datetime.datetime(year, 1, 1, tzinfo=datetime.timezone.utc).timestamp())
failed = False
for zone in ["Asia/Kolkata", "UTC", "America/New_York", "America/Los_Angeles", "Europe/London", "Europe/Berlin",
             "Australia/Sydney", "Australia/Lord_Howe", "America/Santiago", "Asia/Kathmandu", "Asia/Tokyo",
             "America/St_Johns", "Pacific/Auckland", "America/Sao_Paulo", "Asia/Dubai"]:
    tz = subprocess.run(["node", "-e", js], env={**os.environ, "TZ": zone}, capture_output=True, text=True).stdout.strip()
    os.environ["TZ"] = tz
    time.tzset()
    info = zoneinfo.ZoneInfo(zone)
    wrong = sum(time.localtime(t).tm_gmtoff != datetime.datetime.fromtimestamp(t, info).utcoffset().total_seconds()
                for t in range(start, start + 365 * 86400, 3600))
    failed |= wrong > 0 or len(tz) > 63
    print(f"{'OK  ' if not wrong else 'FAIL'} {zone:22} {tz}" + (f"  {wrong} hours wrong" if wrong else ""))
raise SystemExit(failed)
