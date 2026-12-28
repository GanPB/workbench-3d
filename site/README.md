# Workbench 3D — landing page

Static files for <https://ganpb.github.io/workbench/>, ready to publish as the root of a
user-site repository. No build step, no external fonts, no JavaScript beyond the metadata block.

## Publish it

1. On GitHub, create a public repository named exactly **`GanPB.github.io`**, without a README
   (Pages wants the branch to exist and be empty or filled).
2. Copy the contents of this `site/` directory into that repository's root, then commit and push:

   ```bash
   git clone git@github.com:GanPB/GanPB.github.io.git
   cp -R site/. /path/to/GanPB.github.io/
   cd /path/to/GanPB.github.io
   git add -A && git commit -m "Add the Workbench 3D landing page" && git push
   ```

3. In that repository: **Settings → Pages → Build and deployment → Deploy from a branch**,
   branch `main`, folder `/ (root)`.
4. After the first deploy, <https://ganpb.github.io/> redirects to
   <https://ganpb.github.io/workbench/>, which is the canonical URL the page declares.

## After it is live

- Add `https://ganpb.github.io/` as a URL-prefix property in Google Search Console (and Bing
  Webmaster Tools) and submit `https://ganpb.github.io/sitemap.xml`. Indexing a new site is days,
  not months, once the sitemap is submitted.
- Link the page from the app README's Download section, and from the GitHub repository's **Website**
  field.
- A custom domain later only needs a `CNAME` file in this repository root and a DNS record; then
  change the `<link rel="canonical">`, the Open Graph URLs and the sitemap to the new host.

## Keep in step with the app

- The download button points at the app's `releases/latest`; release notes should use the same
  words as the page: *3D sketching*, *push/pull*, *SketchUp-style*, *Windows*, *Linux*.
- `images/bed-frame.png`, `images/chair.png`, `images/dinner-table.png`, `images/dovetail-box.png`,
  `images/finger-joint-box.png` and `images/router-bit-samples.png` are copies of `docs/images/` in
  the app repository; recopy them when the screenshots are retaken.
- The comparison table is deliberately modest. It exists to answer "is this a SketchUp
  alternative?" honestly, not to claim feature parity.
