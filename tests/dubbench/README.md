# dubbench

Measures how well Find serves someone looking for Brazilian Portuguese dubs. Not part of the test suite.

- `titles.json`: the fixed list (new and old films, series, anime, Brazilian titles), with the names TMDB gives the app.
- `fetch.py OUT`: asks the app's sources what the app asks and saves the replies (under a minute).
- `dubbench REPLIES ROWS`: runs the replies through the app's own code and writes each page's list in order. The CMake target is `dubbench`.
- `report.py REPLIES ROWS [CANDIDATES]`: compares the lists with what the evidence says is dubbed. `--wrong` lists every disagreement.

To compare two versions of the app, run `dubbench` from each on the same saved replies.

"Dubbed" is decided from names, sites and the addons' language lines, not from the audio tracks. The app's own rules are close to these, so agreement is partly built in: check a change against another source too, such as the audio lists of torrent-indexer.
