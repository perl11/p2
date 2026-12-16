---
layout: default
title: Download p2
---
Get the source from [github.com/perl11/p2](https://github.com/perl11/p2):

    $ git clone --recursive https://github.com/perl11/p2.git
    $ cd p2
    $ make

You get `bin/p2`. To test it, run:

    $ make test

and run a script with

    $ bin/p2 script.pl

`make install` installs it (`PREFIX=/usr/local` by default). Report problems
[here](https://github.com/perl11/p2/issues).
