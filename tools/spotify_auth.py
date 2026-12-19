#!/usr/bin/env python3
# Copyright 2026 XMOS LIMITED.
# This Software is subject to the terms of the XMOS Public Licence: Version 1.
"""
Authorise the Spotify controller with your Spotify account and write
app_spotify_controller/src/spotify_credentials.h.

This uses the Authorization Code flow with PKCE, so no client secret is
needed. It opens the Spotify login page in a browser and receives the result
on a local web server at http://127.0.0.1:PORT/callback, which must be listed
as a Redirect URI of your app in the Spotify Developer Dashboard.

    python3 tools/spotify_auth.py --client-id <your client ID>

The refresh token it writes gives control of your Spotify playback: the
output file is ignored by git. Never commit or share it.
"""

import argparse
import base64
import hashlib
import http.server
import json
import os
import secrets
import sys
import urllib.error
import urllib.parse
import urllib.request
import webbrowser

AUTHORIZE_URL = "https://accounts.spotify.com/authorize"
TOKEN_URL = "https://accounts.spotify.com/api/token"
SCOPES = "user-read-playback-state user-modify-playback-state user-read-currently-playing"
DEFAULT_OUTPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                              "app_spotify_controller", "src", "spotify_credentials.h")

HEADER = """\
// Written by tools/spotify_auth.py. NEVER commit this file: the refresh token
// gives control of your Spotify playback. It is listed in .gitignore.

#ifndef SPOTIFY_CREDENTIALS_H_
#define SPOTIFY_CREDENTIALS_H_

#define SPOTIFY_CLIENT_ID       "{client_id}"
#define SPOTIFY_REFRESH_TOKEN   "{refresh_token}"

#endif // SPOTIFY_CREDENTIALS_H_
"""


def c_string(value):
    return value.replace("\\", "\\\\").replace('"', '\\"')


def wait_for_code(port, state):
    """Serve http://127.0.0.1:port/callback until it is called once."""
    result = {}

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            url = urllib.parse.urlparse(self.path)
            if url.path != "/callback":
                self.send_error(404)
                return
            query = urllib.parse.parse_qs(url.query)
            if query.get("state", [""])[0] != state:
                result["error"] = "state mismatch"
            elif "error" in query:
                result["error"] = query["error"][0]
            else:
                result["code"] = query.get("code", [""])[0]
            ok = "code" in result
            self.send_response(200 if ok else 400)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.end_headers()
            self.wfile.write(("Authorised: you can close this page.\n" if ok else
                              "Authorisation failed: %s\n" % result["error"]).encode())

        def log_message(self, *args):
            pass

    server = http.server.HTTPServer(("127.0.0.1", port), Handler)
    while not result:
        server.handle_request()
    server.server_close()
    if "error" in result:
        sys.exit("spotify_auth: authorisation failed: %s" % result["error"])
    return result["code"]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--client-id", default=os.environ.get("SPOTIFY_CLIENT_ID"),
                        help="Client ID of your Spotify app (or set SPOTIFY_CLIENT_ID)")
    parser.add_argument("--port", type=int, default=8888,
                        help="Port of the redirect URI http://127.0.0.1:PORT/callback (default 8888)")
    parser.add_argument("--output", default=DEFAULT_OUTPUT, help="Header file to write")
    parser.add_argument("--no-browser", action="store_true",
                        help="Print the login URL instead of opening a browser")
    args = parser.parse_args()
    if not args.client_id:
        parser.error("--client-id is required")

    redirect_uri = "http://127.0.0.1:%d/callback" % args.port
    verifier = secrets.token_urlsafe(64)[:128]
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
    state = secrets.token_urlsafe(16)

    url = AUTHORIZE_URL + "?" + urllib.parse.urlencode({
        "client_id": args.client_id,
        "response_type": "code",
        "redirect_uri": redirect_uri,
        "code_challenge_method": "S256",
        "code_challenge": challenge,
        "scope": SCOPES,
        "state": state,
    })
    print("Redirect URI (must be registered for the app): %s" % redirect_uri)
    if args.no_browser or not webbrowser.open(url):
        print("Open this URL in a browser:\n%s" % url)
    else:
        print("Log in to Spotify in the browser window...")

    code = wait_for_code(args.port, state)

    body = urllib.parse.urlencode({
        "grant_type": "authorization_code",
        "code": code,
        "redirect_uri": redirect_uri,
        "client_id": args.client_id,
        "code_verifier": verifier,
    }).encode()
    request = urllib.request.Request(TOKEN_URL, data=body, headers={
        "Content-Type": "application/x-www-form-urlencoded"})
    try:
        with urllib.request.urlopen(request, timeout=30) as response:
            token = json.load(response)
    except urllib.error.HTTPError as e:
        sys.exit("spotify_auth: token request failed: HTTP %d %s" % (e.code, e.read().decode(errors="replace")))

    if "refresh_token" not in token:
        sys.exit("spotify_auth: the response has no refresh token")
    granted = set(token.get("scope", "").split())
    missing = set(SCOPES.split()) - granted
    if missing:
        print("Warning: scopes not granted: %s" % " ".join(sorted(missing)))

    output = os.path.abspath(args.output)
    fd = os.open(output, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(HEADER.format(client_id=c_string(args.client_id),
                              refresh_token=c_string(token["refresh_token"])))
    print("Wrote %s (do not commit it). Rebuild the application." % output)


if __name__ == "__main__":
    main()
