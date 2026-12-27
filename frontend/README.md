# Cronq download frontend

A static 404-style page with a direct Windows installer download. No build tools or runtime dependencies.

From the repository root, run:

```powershell
python -m http.server 5174 --bind 127.0.0.1 --directory frontend
```

Open http://127.0.0.1:5174 in your browser. Tap or click **HTTP ERROR 404** once to download the latest Windows installer.

Use `frontend` as the static site directory. The link points to
`https://github.com/savenXD/Linux-Handy-overlay/releases/latest/download/eclipse-java-setup.exe`.
Publishing a new non-prerelease GitHub release marked **Latest**, with the installer asset named
`eclipse-java-setup.exe`, updates the download without redeploying the page.
The version in `windows/VERSION`, tag, release notes and installer must agree. The Windows workflow
builds/tests the source, creates the installer and checksum, then publishes those release assets.

Run `node frontend/test-download.mjs` to verify the direct link and installer URL.
Verify the published installer's SHA-256 against `SHA256SUMS.txt`
after release; a successful source push alone does not update the downloadable installer.
