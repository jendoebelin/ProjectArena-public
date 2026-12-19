# The player FAQ

Published at https://jendoebelin.github.io/ProjectArena-public/faq/ (the `faq/` folder of the public repo's gh-pages
branch, beside the asset viewer: a viewer update must keep `faq/`).

- `index.html`: the page. Its pictures live in gh-pages `faq/img/`.
- `shoot.py`: draws the menu pictures with the PC build's picture mode (`--menu PAGE --hover LABEL`). Cover the
  SERVER address on the SETTINGS pictures before publishing, and leave out pages that show sample player names.
- The name tag and the big screen (0.3.31):
  `ProjectArena.exe --selftest ABS.ppm --scene action --names "PLAYER,MOJO" --view 2560 1440 2.8 1.85 0 -90 -2 46`
  and `... --view 1920 1080 0 6.6 6.5 0 14 42`.
- Update it with each release that moves a menu.
