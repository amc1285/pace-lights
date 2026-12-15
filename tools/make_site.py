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
