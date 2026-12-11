# Mission

The decomp rebuilds the Freelancer client, dedicated server and engine as C++ source code that
can be read, built with current tools and changed.

What stays as in the original:

- the gameplay: the numbers of the game data and of the code, the economy, the AI and the
  physics;
- every value that both sides of a multiplayer game must agree on;
- the bytes of network packets and of save files, so that a decomp client plays on a server of
  the original game.

Within these bounds the code is written in the form that reads best, and it may differ from the
original's code, data layouts and exported names. The decomp fixes bugs of the original, runs on
current Windows, contains the functions of the community modification Freelancer: HD Edition,
checks the network input of the server, and defaults a set of settings to modern values. Every
difference that a player, server owner or modder meets is listed in
[deviations.md](deviations.md).
