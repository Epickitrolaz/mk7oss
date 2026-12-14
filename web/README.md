# MK7OSS web UI

React 19 + TypeScript + Vite recreation of the stock WiFi Pineapple Mark VII
web interface. The layout, components, colours and workflows follow the
original Angular UI 1:1; the implementation is independent and built for
further extension.

```sh
npm install
npm run dev      # http://localhost:5173 with API proxied? see below
npm run build    # emits ../ui, which mk7d serves at /
```

The dev server needs the device API on the same origin; the simplest setup is
to run `mk7d` on the device and use a local static+proxy server (see
`tools/deploy-emulator.sh` and the testing docs), or add a Vite proxy to
`http://172.16.42.1:1471`.

Structure:

```
src/
  App.tsx            routes
  auth.tsx           login/setup/session state
  api.ts             fetch client (bearer token)
  layout.tsx         toolbar, sidenav, notifications, dialogs
  components.tsx     Material-style primitives, charts, fields, dialogs
  theme.css          design tokens and component styles
  pages/             dashboard, campaigns, recon, logging, modules
  pages/pineap/      PineAP sections
  pages/settings/    settings sections
```
