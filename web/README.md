# Browser build

```sh
make web
python3 -m http.server 8080 --bind 127.0.0.1 --directory build/web
```

Open [the local game](http://127.0.0.1:8080/) and start the emulator.
Use the arrow keys and Enter in menus. Drag a slime or hold Space and
press an arrow to shift a row or column.

Deploy the contents of `build/web` to a static HTTP or HTTPS host. The
page loads js-dos from its CDN and the bundle contains the DOS game.
