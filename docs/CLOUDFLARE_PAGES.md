# Automatic Cloudflare Pages deployment

This is a static Cloudflare **Pages** project with Git integration, not a Workers project. There is no separate backend, GitHub Actions workflow, or manual binary upload required. The optional Voice server runs only on the user's own computer.

## One-time setup

1. Push the contents of the project root (not the enclosing ZIP directory) to the existing GitHub repository's `main` branch.
2. In Cloudflare, open **Workers & Pages**, create a Pages application and connect the repository through Git integration.
3. Configure the following values:

| Setting | Value |
| --- | --- |
| Repository | `lepczynski-cloud/crowpanel_AI_assistant` |
| Production branch | `main` |
| Framework preset | None |
| Build command | `bash scripts/build_pages.sh` |
| Build output directory | `web` |
| Root directory | Repository root (default / blank) |
| Build system | v3 (or supported current Pages build image) |
| Build environment variable | `PYTHON_VERSION=3.12.10` |
| Suggested custom domain | `local-desk-ai.lepczynski.it` |

Use a supported Python 3.12 patch release if your selected Pages build image does not offer that exact patch. The custom domain is a proposal; attach the chosen subdomain in the Pages project's Custom domains settings. The website uses relative asset/firmware URLs so it works on both the generated `pages.dev` address and a custom domain.

## Every push

The build script refuses local secrets, clears previous public artifacts and the selected firmware build, creates a private build environment, installs the pinned build tools, runs the release tests, and compiles `crowpanel_v12_local_ai` with PlatformIO. It uses the bootloader produced by PlatformIO, the original 16 MB partition table and the framework's `boot_app0.bin` to generate the full factory image. It also exports the app-only binary and optional Voice ZIP. The release version is read from the firmware source, with the first seven characters of the Git commit appended to the manifest and build metadata. No hardcoded second firmware version in the web page needs manual updates.

Before deployment the verifier checks the ESP32-S3 chip headers, flash settings, partition layout, factory app contents, blank NVS, binary lengths, manifest offsets, archive and SHA-256 metadata. A nonzero exit code fails the deployment. Cloudflare continues serving the last successful production deployment when a new one fails. Other branches can have their own preview deployments if enabled in Pages.

Only `web/` is deployed. Build tools, models, private config, source firmware and local Voice environments are not exposed as website assets. The optional companion ZIP intentionally includes the Voice source and license but no model files or virtual environment.

## Build locally (Linux/macOS or WSL)

```bash
bash scripts/build_pages.sh
python3 -m http.server 8000 --directory web
```

Open `http://localhost:8000`. The first command requires access to PyPI and PlatformIO registries, Python 3.12, Git and the usual build environment. The build intentionally refuses a local `include/secrets.h`; use a clean checkout for public releases. Do not copy private build artifacts into `web/firmware/`.

To preview just the HTML before firmware has been compiled, run only the HTTP server; the release controls correctly remain unavailable.

## Troubleshooting

- If the Cloudflare dashboard asks for a `wrangler deploy` command, you are configuring a Workers build instead of Pages. Use the Pages Git integration and output directory above.
- If firmware checks fail, inspect the build output; do not bypass the checks or substitute a binary from another device.
- If a new compiler or partition layout is desired, update the release validation and explicitly test on the hardware before publishing a new browser installer.
- A new firmware version should also be reflected in the firmware source and relevant release notes; the build commit suffix already distinguishes every successful build even if the semantic version stays the same.

References: [Pages build configuration](https://developers.cloudflare.com/pages/configuration/build-configuration/), [Pages Git integration](https://developers.cloudflare.com/pages/get-started/git-integration/), [ESP Web Tools](https://esphome.github.io/esp-web-tools/).
