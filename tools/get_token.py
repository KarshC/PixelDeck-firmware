# get_token.py - run once on your PC to get the Spotify refresh token (README: Setup, step 3).
# Fill in CLIENT_ID and CLIENT_SECRET below from your own Spotify app at
# https://developer.spotify.com/dashboard, and add http://127.0.0.1:8888/callback
# as a redirect URI there. Do not commit this file once you have filled it in.
import base64, http.server, json, secrets, urllib.parse, urllib.request, webbrowser

CLIENT_ID = "your-client-id"
CLIENT_SECRET = "your-client-secret"
REDIRECT_URI = "http://127.0.0.1:8888/callback"
SCOPES = "user-read-currently-playing user-read-playback-state user-modify-playback-state"

state = secrets.token_urlsafe(16)
done = False

class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        global done
        q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
        if q.get("state", [None])[0] != state or "code" not in q:
            self.send_response(400); self.end_headers(); return
        body = urllib.parse.urlencode({
            "grant_type": "authorization_code",
            "code": q["code"][0],
            "redirect_uri": REDIRECT_URI,
        }).encode()
        basic = base64.b64encode(f"{CLIENT_ID}:{CLIENT_SECRET}".encode()).decode()
        req = urllib.request.Request(
            "https://accounts.spotify.com/api/token", data=body,
            headers={"Authorization": f"Basic {basic}",
                     "Content-Type": "application/x-www-form-urlencoded"})
        tokens = json.load(urllib.request.urlopen(req))
        print("\nREFRESH TOKEN:\n" + tokens["refresh_token"] + "\n")
        self.send_response(200); self.end_headers()
        self.wfile.write(b"Done. Copy the refresh token from the terminal and close this tab.")
        done = True

server = http.server.HTTPServer(("127.0.0.1", 8888), Handler)
webbrowser.open("https://accounts.spotify.com/authorize?" + urllib.parse.urlencode({
    "client_id": CLIENT_ID, "response_type": "code",
    "redirect_uri": REDIRECT_URI, "scope": SCOPES, "state": state}))
while not done:
    server.handle_request()
