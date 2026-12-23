#!/usr/bin/env python3
"""Makes the list of live TV channels that FOS TV shows without any setup.

    python3 tools/channels.py DIRECTORY system/channels.m3u

DIRECTORY holds channels.json, streams.json, blocklist.json and logos.json of https://github.com/iptv-org/api
(Unlicense). That collection is open to everyone and also has copies of paid channels in it, so only a part is taken:

  * the stream comes from the broadcaster's own domain, or from a company that broadcasters pay to deliver it,
  * the channel can be watched for free: no pay TV brands, nothing for adults, nothing on the takedown list,
  * the address delivers pictures right now. One that only answers in its own country is marked as such.

This is a careful choice by rules, not a legal opinion. A channel that should not be here goes to OUT.
"""
import collections, concurrent.futures, datetime, json, re, sys, threading, time, unicodedata, urllib.error, urllib.parse, urllib.request

# Delivery companies that work for the broadcasters themselves, and broadcasters whose stream domain is not that of their website.
HOSTS = set("""
trt.com.tr daioncdn.net ercdn.net duhnet.tv mncdn.com mediatriple.net artidijitalmedya.com taksimbilisim.com yayin.com.tr
radyotelekomtv.com radyotelekom.com.tr netmedya.net rocketcdn.com
rai.it mediaset.net msvdn.net xdevel.com fluid.stream enhanced.live rtve.es 3catdirectes.cat rtp.pt tv5monde.com france24.com
arte.tv ndr.de zdf.de ard-mcdn.de 3qsdn.com pluscdn.pl orf.at srgssr.ch vrtcdn.be rtbf.be npo.nl nos.nl
bbci.co.uk simplestreamcdn.com rte.ie nrk.no svt.se dr.dk yle.fi ruv.is err.ee ltv.lv lrt.lt cdnvideo.ru smotrim.ru
broadpeak-aas.com siliconweb.com interspace.com beltelecom.by euronews.com bloomberg.com cgtn.com cgtn.net nhkworld.jp nhk.or.jp
ebs.co.kr kbs.co.kr getaj.net aljazeera.net edgenextcdn.net mangomolo.com hibridcdn.net itworkscdn.net telewebion.ir presstv.ir
mdstrm.com dps.live dpsgo.com rudo.video cbc.ca pbs.org nasa.gov abc.net.au
amagi.tv wurl.com wurl.tv frequency.stream cablecast.tv telvue.com pluto.tv akamaized.net akamaihd.net
""".split())
# Anyone can rent these, so a host here counts only while it carries very few channels of one country.
RENTED = {"cloudfront.net", "streamlock.net", "wowza.com", "cdn77.org", "5centscdn.com", "azureedge.net", "fastly.net", "gcdn.co", "livepush.io", "castr.com", "dacast.com"}
# Carriers of other people's channels, and services that ask their viewers for money.
OUT_HOSTS = {"wns.live", "omxx.net", "antenaplay.ro"}
PAID = re.compile(r"\b(" + "|".join("""be ?in|hbo|cinemax|canal ?\\+|canal plus|sky sports?|sky cinema|sky atlantic|sky uno|sky max|sky witness|sky crime|sky showcase
espn|fox|fox ?sports|fox ?life|fox ?crime|fox ?movies|fx|fxx|disney|cartoon network|cartoonito|boomerang|nick|nickelodeon|nicktoons|mtv|baby ?tv|axn|amc|syfy|tnt|tbs|cnn
showtime|starz|discovery|animal planet|tlc|dazn|setanta|eurosport|sport ?tv|s ?sport|tivibu|digiturk|d-?smart|movistar|star sports|sony sports|sony ten|sony sab|sony max|sony tv
zee|colors|willow|supersport|arena ?sport|polsat sport|viaplay|viasat|tv ?1000|national geographic|nat ?geo|history|lifetime|a&e|paramount|comedy central|bet|usa network
bravo|hallmark|astro|tvb jade|wowow|j ?sports""".replace("\n", "|").split("|")) + r")\b", re.I)
FREE = {"CNNTurk.tr", "MTVLebanon.lb", "MTV3.fi"} # Their names look paid.
OUT = set()
# The channels that most people look for stand in front of the others of their country.
FIRST = {"TR": """TRT 1,ATV,Kanal D,Show TV,Star TV,NOW,TV8,Kanal 7,Beyaz TV,360,TRT 2,TRT Haber,NTV,A Haber,Habertürk TV,Halk TV,CNBC-e,24 TV,Bloomberg HT,
TRT Spor,TRT Spor Yildiz,A Spor,HTSpor TV,TRT Çocuk,Minika Çocuk,Minika Go,TRT Belgesel,TRT Müzik,Kral Pop TV,PowerTürk TV,Power TV,Number 1 TV""".replace("\n", "").split(",")}

# An address with a key in it was made for somebody, not for everybody.
KEYED = re.compile(r"[?&](hdnts|hdnea|_upt|sign|sig|signature|token|wmsauthsign|auth|key|user|username|pass|password)=", re.I)

def base(host):
    if re.fullmatch(r"[\d.]+|.*:.*", host or ""): return ""
    parts = (host or "").split(".")
    short = len(parts) > 2 and len(parts[-1]) == 2 and parts[-2] in ("com", "co", "net", "org", "gov", "edu", "ac", "or", "tv", "gob", "go", "mil")
    return ".".join(parts[-3 if short else -2:])

def plain(name):
    return "".join(c for c in unicodedata.normalize("NFKD", name.replace("ı", "i")) if not unicodedata.combining(c)).casefold()

turns = collections.defaultdict(lambda: threading.Semaphore(8)) # Do not press one server too hard, it would refuse.

def answers(url):
    with turns[urllib.parse.urlparse(url).hostname]: return ask(url)

def fetch(url, limit):
    """The first bytes and the final address, or the word for a refusal."""
    request = urllib.request.Request(url, headers={"User-Agent": "FOS-TV/0.9"})
    for attempt in range(2):
        if attempt: time.sleep(1)
        try:
            with urllib.request.urlopen(request, timeout=7) as answer: return answer.read(limit), answer.geturl()
        except urllib.error.HTTPError as error:
            if error.code in (403, 451): return "home", url
            if error.code in (400, 404, 410): break
        except Exception: pass
    return "no", url

def ask(url):
    """Go all the way down to a piece of the picture: some servers hand out the playlist and nothing else."""
    for depth in range(3):
        data, url = fetch(url, 1 << 20)
        if isinstance(data, str): return data
        text = data.decode("utf-8", "replace")
        if "#EXTM3U" not in text[:600]: return "no"
        lines = [line.strip() for line in text.splitlines() if line.strip() and not line.startswith("#")]
        if not lines: return "no"
        if "#EXT-X-STREAM-INF" in text: url = urllib.parse.urljoin(url, lines[0])
        else:
            data, _ = fetch(urllib.parse.urljoin(url, lines[-1]), 2000)
            return data if isinstance(data, str) else "yes" if len(data) >= 188 else "no"
    return "no"

def main():
    load = lambda name: json.load(open(f"{sys.argv[1]}/{name}.json"))
    channels = {c["id"]: c for c in load("channels")}
    blocked = {entry["channel"] for entry in load("blocklist")}
    logos = {}
    for logo in load("logos"):
        if logo.get("format") in ("PNG", "JPEG") and logo["url"].startswith("https://") and (logo["channel"] not in logos): logos[logo["channel"]] = logo["url"]
    streams = [s for s in load("streams") if s.get("channel") in channels and s["url"].startswith(("http://", "https://")) and not s.get("referrer") and not s.get("user_agent")]
    shared = collections.defaultdict(set)
    for s in streams: shared[urllib.parse.urlparse(s["url"]).hostname].add(s["channel"])
    chosen = collections.defaultdict(list)
    for s in streams:
        c, host = channels[s["channel"]], urllib.parse.urlparse(s["url"]).hostname or ""
        where, own = base(host), base(urllib.parse.urlparse(c.get("website") or "").hostname)
        if host.endswith(".turknet.ercdn.net"): continue # Meant for the customers of one internet provider, and refuses most others.
        if KEYED.search(s["url"]) or "@" in urllib.parse.urlparse(s["url"]).netloc: continue
        if not where or where in OUT_HOSTS or c["id"] in blocked or c["id"] in OUT or c.get("is_nsfw") or c.get("closed"): continue
        if c["id"] not in FREE and any(PAID.search(name) for name in [c["name"], *c.get("alt_names", [])]): continue
        rented = where in RENTED and len(shared[host]) <= 3 and len({channels[i]["country"] for i in shared[host]}) == 1
        if not (where == own or where in HOSTS or rented): continue
        size = int(re.sub(r"\D", "", s.get("quality") or "") or 0)
        chosen[c["id"]].append((where == own, min(size, 1080), s["url"].startswith("https"), s["url"]))
    todo = [url for options in chosen.values() for *_, url in options]
    with concurrent.futures.ThreadPoolExecutor(200) as pool: state = dict(zip(todo, pool.map(answers, todo)))
    # Once more, for those that only answer now and then.
    todo = [url for url in todo if state[url] == "yes"]
    with concurrent.futures.ThreadPoolExecutor(200) as pool: state.update(zip(todo, pool.map(answers, todo)))
    lines, count = [], collections.Counter()
    clean = lambda value: re.sub(r'[\r\n"]+', " ", value).strip()
    for identity, options in chosen.items():
        c = channels[identity]
        for wanted in ("yes", "home"):
            urls = [option for option in sorted(options, reverse=True) if state[option[-1]] == wanted]
            if not urls: continue
            count[c["country"], wanted] += 1
            mark = ' fos-home="1"' if wanted == "home" else ""
            logo = f' tvg-logo="{clean(logos[identity])}"' if identity in logos else ""
            # The collection writes names without their accents. The full spelling is often among the other names.
            name = next((other for other in c.get("alt_names", []) if other != c["name"] and plain(other) == plain(c["name"])), c["name"])
            country = {"UK": "GB"}.get(c["country"], c["country"])
            front = FIRST.get(country, [])
            order = (country, front.index(name) if name in front else len(front), plain(name))
            lines.append((order, f'#EXTINF:-1 tvg-id="{clean(identity)}"{logo}{mark} group-title="{country}",{clean(name)}\n{urls[0][-1]}\n'))
            break
    with open(sys.argv[2], "w") as target:
        target.write(f"#EXTM3U\n# {datetime.date.today()}\n# Made by tools/channels.py from the collection of iptv-org (Unlicense).\n" + "".join(text for _, text in sorted(lines)))
    print(len(chosen), "candidates,", sum(v for k, v in count.items() if k[1] == "yes"), "answer,", sum(v for k, v in count.items() if k[1] == "home"), "only at home,", len({k[0] for k in count}), "countries")

main()
