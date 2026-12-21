# Builds site/app.html (installable phone app, Bluetooth) and site/simulator.html
# from web/control.html. Run after changing web/control.html:  python3 tools/make_site.py
import os
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
page = open(os.path.join(root, "web", "control.html")).read()
app_head = ('<link rel="manifest" href="manifest.webmanifest">\n'
            '<link rel="icon" href="icon-192.png">\n<link rel="apple-touch-icon" href="icon-192.png">\n')
sw = '<script>if ("serviceWorker" in navigator) navigator.serviceWorker.register("sw.js").catch(() => {});</script>\n</body>'
app = page.replace("<title>Pace Lights Control</title>", "<title>Pace Lights</title>\n" + app_head, 1).replace("</body>", sw, 1)
app = app.replace('setConn(false, "Demo mode, not connected")', 'setConn(false, "Not connected: tap Connect by Bluetooth")')
open(os.path.join(root, "site", "app.html"), "w").write(app)
sim = page.replace("<title>Pace Lights Control</title>", "<title>Pace Lights Simulator</title>\n" + app_head, 1).replace("</body>", sw, 1)
sim = sim.replace("<h1>Pace Lights Control</h1>", "<h1>Pace Lights Simulator</h1>", 1).replace('setConn(false, "Demo mode, not connected")', 'setConn(false, "Simulator")')
sim = sim.replace('if (navigator.bluetooth && location.protocol === "https:")', 'if (false)')
open(os.path.join(root, "site", "simulator.html"), "w").write(sim)
print("wrote site/app.html and site/simulator.html")

# site/track.html: the simulator in Track mode only, for track coaches. No swim settings,
# its own saved setup, and the strip set up like the real one (five 5 m reels at 60 LEDs/m).
def one(s, a, b):
    assert s.count(a) == 1, a
    return s.replace(a, b)
trk = sim.replace("<title>Pace Lights Simulator</title>", "<title>Track Pace Lights Simulator</title>", 1)
trk = trk.replace("<h1>Pace Lights Simulator</h1>", "<h1>Track Pace Lights Simulator</h1>", 1)
trk = one(trk, 'localStorage.getItem("paceLightsCtl")', 'localStorage.getItem("paceLightsTrackSim")')
trk = one(trk, 'localStorage.setItem("paceLightsCtl"', 'localStorage.setItem("paceLightsTrackSim"')
trk = one(trk, 'let state = { sport: "swim", track: null, lightLen: 2, brightness: 100, ledsPerLane: 686, ledsPerM: 0, ledsPerReel: 0, gapIn: 0,',
               'let state = { sport: "track", track: null, lightLen: 2, brightness: 100, ledsPerLane: 1500, ledsPerM: 60, ledsPerReel: 300, gapIn: 14,')
trk = one(trk, 'if (state.sport !== "track") state.sport = "swim";', 'state.sport = "track";')
trk = one(trk, '<body>', '<body class="track">')
trk = one(trk, "</style>", "#sport, label:has(> #sport), #settings, #funCard, #bright, label:has(> #bright), #reset { display: none !important; }\n</style>")
trk = one(trk, 'Changes save to the lights as you make them. <span class="swim-only">The pool view below mirrors what the lights in the water are showing.</span><span class="track-only">The track view below mirrors what the lights are showing.</span>',
          'This shows what a 26.4 m LED strip laid along the track or runway would do. Pick a mode, change the numbers and tap <b>Go</b>. The track view shows the lights; the white triangle is where the athlete should be. Nothing here connects to real lights, and your setups stay on this device.')
trk = one(trk, "Track: lane 1 strip, ${f2(L)} m", "LED strip: ${f2(L)} m")
trk = one(trk, "`Lane 1 strip: ${g.n} LEDs, ${f2(stripM())} m`", "`LED strip: ${g.n} LEDs, ${f2(stripM())} m`")
open(os.path.join(root, "site", "track.html"), "w").write(trk)
print("wrote site/track.html")
