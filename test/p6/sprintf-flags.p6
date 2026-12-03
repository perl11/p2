# sprintf: rakudo's handling of the # + space 0 - flags, precision and %b / %c / %s
say sprintf("%#x|%#o|%#b|%#X", 255, 8, 5, 255);        #=> 0xff|010|0b101|0XFF
say sprintf("%x|%o|%b", -64, -64, -4);                 #=> -40|-100|-100
say sprintf("%#08x|%08o|%08d|%#08b", 4, -64, -4, 4);   #=> 000000x4|0000-100|-0000004|0b000100
say sprintf("%+.3d|%.3d|% .2b|%.3x", 4, -4, 1, -4);    #=> +004|-04| 01|0-4
say sprintf("[%.0d|%.0b|%+.0d]", 0, 0, 0);             #=> [||+]
say sprintf("%c|%3c|%-3c|%03c", 65, 66, 67, 68);       #=> A|  B|C  |00D
say sprintf("%c", 129419);                             #=> 🦋
say sprintf("%-5s|%05s|%.2s|%08.2s", "ab", "ab", "🦋🦋🦋", "Foo"); #=> ab   |000ab|🦋🦋|      Fo
say sprintf("%#.0f|%-08.2f|%-+08.2f", 0, 1, 1);        #=> 0|0001.000|+0001.00
say sprintf("%.*d", 3, 5);                             #=> 005
