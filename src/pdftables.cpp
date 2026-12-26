// Tables for reading the letters of PDF files: Adobe's glyph names (from the Adobe Glyph List, BSD licence), the encodings of
// simple fonts and the widths of fonts a file need not bring. Made by tools/make_pdf_tables.py.
#include "pdffont.h"

namespace pdf {

// name and letter (hexadecimal), in the order of the names
const char kGlyphNames[] =
    "A 41 AE c6 AEacute 1fc AEmacron 1e2 Aacute c1 Abreve 102 Abreveacute 1eae Abrevecyrillic 4d0 Abrevedotbelow 1eb6 Abrevegrave 1eb0 Abrevehookabove 1eb2"
    " Abrevetilde 1eb4 Acaron 1cd Acircle 24b6 Acircumflex c2 Acircumflexacute 1ea4 Acircumflexdotbelow 1eac Acircumflexgrave 1ea6 Acircumflexhookabove 1ea"
    "8 Acircumflextilde 1eaa Acyrillic 410 Adblgrave 200 Adieresis c4 Adieresiscyrillic 4d2 Adieresismacron 1de Adotbelow 1ea0 Adotmacron 1e0 Agrave c0 Aho"
    "okabove 1ea2 Aiecyrillic 4d4 Ainvertedbreve 202 Alpha 391 Alphatonos 386 Amacron 100 Aogonek 104 Aring c5 Aringacute 1fa Aringbelow 1e00 Atilde c3 B 4"
    "2 Bcircle 24b7 Bdotaccent 1e02 Bdotbelow 1e04 Becyrillic 411 Beta 392 Bhook 181 Blinebelow 1e06 Btopbar 182 C 43 Cacute 106 Ccaron 10c Ccedilla c7 Cce"
    "dillaacute 1e08 Ccircle 24b8 Ccircumflex 108 Cdot 10a Cdotaccent 10a Cheabkhasiancyrillic 4bc Checyrillic 427 Chedescendercyrillic 4b6 Chedieresiscyri"
    "llic 4f4 Chekhakassiancyrillic 4cb Chi 3a7 Chook 187 D 44 DZ 1f1 DZcaron 1c4 Dafrican 189 Dcaron 10e Dcedilla 1e10 Dcircle 24b9 Dcircumflexbelow 1e12 "
    "Dcroat 110 Ddotaccent 1e0a Ddotbelow 1e0c Decyrillic 414 Deicoptic 3ee Delta 2206 Deltagreek 394 Dhook 18a Digammagreek 3dc Djecyrillic 402 Dlinebelow"
    " 1e0e Dslash 110 Dtopbar 18b Dz 1f2 Dzcaron 1c5 Dzeabkhasiancyrillic 4e0 Dzecyrillic 405 Dzhecyrillic 40f E 45 Eacute c9 Ebreve 114 Ecaron 11a Ecedill"
    "abreve 1e1c Ecircle 24ba Ecircumflex ca Ecircumflexacute 1ebe Ecircumflexbelow 1e18 Ecircumflexdotbelow 1ec6 Ecircumflexgrave 1ec0 Ecircumflexhookabov"
    "e 1ec2 Ecircumflextilde 1ec4 Ecyrillic 404 Edblgrave 204 Edieresis cb Edot 116 Edotaccent 116 Edotbelow 1eb8 Efcyrillic 424 Egrave c8 Ehookabove 1eba "
    "Eightroman 2167 Einvertedbreve 206 Eiotifiedcyrillic 464 Elcyrillic 41b Elevenroman 216a Emacron 112 Emacronacute 1e16 Emacrongrave 1e14 Emcyrillic 41"
    "c Encyrillic 41d Endescendercyrillic 4a2 Eng 14a Enghecyrillic 4a4 Enhookcyrillic 4c7 Eogonek 118 Eopen 190 Epsilon 395 Epsilontonos 388 Ercyrillic 42"
    "0 Ereversed 18e Ereversedcyrillic 42d Escyrillic 421 Esdescendercyrillic 4aa Esh 1a9 Eta 397 Etatonos 389 Eth d0 Etilde 1ebc Etildebelow 1e1a Euro 20a"
    "c Ezh 1b7 Ezhcaron 1ee Ezhreversed 1b8 F 46 Fcircle 24bb Fdotaccent 1e1e Feicoptic 3e4 Fhook 191 Fitacyrillic 472 Fiveroman 2164 Fourroman 2163 G 47 G"
    "acute 1f4 Gamma 393 Gammaafrican 194 Gangiacoptic 3ea Gbreve 11e Gcaron 1e6 Gcedilla 122 Gcircle 24bc Gcircumflex 11c Gcommaaccent 122 Gdot 120 Gdotac"
    "cent 120 Gecyrillic 413 Ghemiddlehookcyrillic 494 Ghestrokecyrillic 492 Gheupturncyrillic 490 Ghook 193 Gjecyrillic 403 Gmacron 1e20 Gstroke 1e4 H 48 "
    "H18533 25cf H18543 25aa H18551 25ab H22073 25a1 Haabkhasiancyrillic 4a8 Hadescendercyrillic 4b2 Hardsigncyrillic 42a Hbar 126 Hbrevebelow 1e2a Hcedill"
    "a 1e28 Hcircle 24bd Hcircumflex 124 Hdieresis 1e26 Hdotaccent 1e22 Hdotbelow 1e24 Horicoptic 3e8 I 49 IAcyrillic 42f IJ 132 IUcyrillic 42e Iacute cd I"
    "breve 12c Icaron 1cf Icircle 24be Icircumflex ce Icyrillic 406 Idblgrave 208 Idieresis cf Idieresisacute 1e2e Idieresiscyrillic 4e4 Idot 130 Idotaccen"
    "t 130 Idotbelow 1eca Iebrevecyrillic 4d6 Iecyrillic 415 Ifraktur 2111 Igrave cc Ihookabove 1ec8 Iicyrillic 418 Iinvertedbreve 20a Iishortcyrillic 419 "
    "Imacron 12a Imacroncyrillic 4e2 Iocyrillic 401 Iogonek 12e Iota 399 Iotaafrican 196 Iotadieresis 3aa Iotatonos 38a Istroke 197 Itilde 128 Itildebelow "
    "1e2c Izhitsacyrillic 474 J 4a Jcircle 24bf Jcircumflex 134 Jecyrillic 408 K 4b Kabashkircyrillic 4a0 Kacute 1e30 Kacyrillic 41a Kadescendercyrillic 49"
    "a Kahookcyrillic 4c3 Kappa 39a Kastrokecyrillic 49e Kcaron 1e8 Kcedilla 136 Kcircle 24c0 Kcommaaccent 136 Kdotbelow 1e32 Khacyrillic 425 Kheicoptic 3e"
    "6 Khook 198 Kjecyrillic 40c Klinebelow 1e34 Koppacyrillic 480 Koppagreek 3de Ksicyrillic 46e L 4c LJ 1c7 Lacute 139 Lambda 39b Lcaron 13d Lcedilla 13b"
    " Lcircle 24c1 Lcircumflexbelow 1e3c Lcommaaccent 13b Ldot 13f Ldotaccent 13f Ldotbelow 1e36 Ldotbelowmacron 1e38 Lj 1c8 Ljecyrillic 409 Llinebelow 1e3"
    "a Lslash 141 M 4d Macute 1e3e Mcircle 24c2 Mdotaccent 1e40 Mdotbelow 1e42 Mturned 19c Mu 39c N 4e NJ 1ca Nacute 143 Ncaron 147 Ncedilla 145 Ncircle 24"
    "c3 Ncircumflexbelow 1e4a Ncommaaccent 145 Ndotaccent 1e44 Ndotbelow 1e46 Nhookleft 19d Nineroman 2168 Nj 1cb Njecyrillic 40a Nlinebelow 1e48 Ntilde d1"
    " Nu 39d O 4f OE 152 Oacute d3 Obarredcyrillic 4e8 Obreve 14e Ocaron 1d1 Ocenteredtilde 19f Ocircle 24c4 Ocircumflex d4 Ocircumflexacute 1ed0 Ocircumfl"
    "exdotbelow 1ed8 Ocircumflexgrave 1ed2 Ocircumflexhookabove 1ed4 Ocircumflextilde 1ed6 Ocyrillic 41e Odblacute 150 Odblgrave 20c Odieresis d6 Odieresis"
    "cyrillic 4e6 Odotbelow 1ecc Ograve d2 Ohm 2126 Ohookabove 1ece Ohorn 1a0 Ohornacute 1eda Ohorndotbelow 1ee2 Ohorngrave 1edc Ohornhookabove 1ede Ohornt"
    "ilde 1ee0 Ohungarumlaut 150 Oi 1a2 Oinvertedbreve 20e Omacron 14c Omacronacute 1e52 Omacrongrave 1e50 Omega 2126 Omegacyrillic 460 Omegagreek 3a9 Omeg"
    "aroundcyrillic 47a Omegatitlocyrillic 47c Omegatonos 38f Omicron 39f Omicrontonos 38c Oneroman 2160 Oogonek 1ea Oogonekmacron 1ec Oopen 186 Oslash d8 "
    "Oslashacute 1fe Ostrokeacute 1fe Otcyrillic 47e Otilde d5 Otildeacute 1e4c Otildedieresis 1e4e P 50 Pacute 1e54 Pcircle 24c5 Pdotaccent 1e56 Pecyrilli"
    "c 41f Pemiddlehookcyrillic 4a6 Phi 3a6 Phook 1a4 Pi 3a0 Psi 3a8 Psicyrillic 470 Q 51 Qcircle 24c6 R 52 Racute 154 Rcaron 158 Rcedilla 156 Rcircle 24c7"
    " Rcommaaccent 156 Rdblgrave 210 Rdotaccent 1e58 Rdotbelow 1e5a Rdotbelowmacron 1e5c Rfraktur 211c Rho 3a1 Rinvertedbreve 212 Rlinebelow 1e5e Rsmallinv"
    "ertedsuperior 2b6 S 53 SF010000 250c SF020000 2514 SF030000 2510 SF040000 2518 SF050000 253c SF060000 252c SF070000 2534 SF080000 251c SF090000 2524 S"
    "F100000 2500 SF110000 2502 SF190000 2561 SF200000 2562 SF210000 2556 SF220000 2555 SF230000 2563 SF240000 2551 SF250000 2557 SF260000 255d SF270000 25"
    "5c SF280000 255b SF360000 255e SF370000 255f SF380000 255a SF390000 2554 SF400000 2569 SF410000 2566 SF420000 2560 SF430000 2550 SF440000 256c SF45000"
    "0 2567 SF460000 2568 SF470000 2564 SF480000 2565 SF490000 2559 SF500000 2558 SF510000 2552 SF520000 2553 SF530000 256b SF540000 256a Sacute 15a Sacute"
    "dotaccent 1e64 Sampigreek 3e0 Scaron 160 Scarondotaccent 1e66 Scedilla 15e Schwa 18f Schwacyrillic 4d8 Schwadieresiscyrillic 4da Scircle 24c8 Scircumf"
    "lex 15c Scommaaccent 218 Sdotaccent 1e60 Sdotbelow 1e62 Sdotbelowdotaccent 1e68 Sevenroman 2166 Shacyrillic 428 Shchacyrillic 429 Sheicoptic 3e2 Shhac"
    "yrillic 4ba Shimacoptic 3ec Sigma 3a3 Sixroman 2165 Softsigncyrillic 42c Stigmagreek 3da T 54 Tau 3a4 Tbar 166 Tcaron 164 Tcedilla 162 Tcircle 24c9 Tc"
    "ircumflexbelow 1e70 Tcommaaccent 162 Tdotaccent 1e6a Tdotbelow 1e6c Tecyrillic 422 Tedescendercyrillic 4ac Tenroman 2169 Tetsecyrillic 4b4 Theta 398 T"
    "hook 1ac Thorn de Threeroman 2162 Tlinebelow 1e6e Tonefive 1bc Tonesix 184 Tonetwo 1a7 Tretroflexhook 1ae Tsecyrillic 426 Tshecyrillic 40b Twelveroman"
    " 216b Tworoman 2161 U 55 Uacute da Ubreve 16c Ucaron 1d3 Ucircle 24ca Ucircumflex db Ucircumflexbelow 1e76 Ucyrillic 423 Udblacute 170 Udblgrave 214 U"
    "dieresis dc Udieresisacute 1d7 Udieresisbelow 1e72 Udieresiscaron 1d9 Udieresiscyrillic 4f0 Udieresisgrave 1db Udieresismacron 1d5 Udotbelow 1ee4 Ugra"
    "ve d9 Uhookabove 1ee6 Uhorn 1af Uhornacute 1ee8 Uhorndotbelow 1ef0 Uhorngrave 1eea Uhornhookabove 1eec Uhorntilde 1eee Uhungarumlaut 170 Uhungarumlaut"
    "cyrillic 4f2 Uinvertedbreve 216 Ukcyrillic 478 Umacron 16a Umacroncyrillic 4ee Umacrondieresis 1e7a Uogonek 172 Upsilon 3a5 Upsilon1 3d2 Upsilonafrica"
    "n 1b1 Upsilondieresis 3ab Upsilonhooksymbol 3d2 Upsilontonos 38e Uring 16e Ushortcyrillic 40e Ustraightcyrillic 4ae Utilde 168 Utildeacute 1e78 Utilde"
    "below 1e74 V 56 Vcircle 24cb Vdotbelow 1e7e Vecyrillic 412 Vhook 1b2 Vtilde 1e7c W 57 Wacute 1e82 Wcircle 24cc Wcircumflex 174 Wdieresis 1e84 Wdotacce"
    "nt 1e86 Wdotbelow 1e88 Wgrave 1e80 X 58 Xcircle 24cd Xdieresis 1e8c Xdotaccent 1e8a Xi 39e Y 59 Yacute dd Yatcyrillic 462 Ycircle 24ce Ycircumflex 176"
    " Ydieresis 178 Ydotaccent 1e8e Ydotbelow 1ef4 Yericyrillic 42b Yerudieresiscyrillic 4f8 Ygrave 1ef2 Yhook 1b3 Yhookabove 1ef6 Yicyrillic 407 Ytilde 1e"
    "f8 Yusbigcyrillic 46a Yusbigiotifiedcyrillic 46c Yuslittlecyrillic 466 Z 5a Zacute 179 Zcaron 17d Zcircle 24cf Zcircumflex 1e90 Zdot 17b Zdotaccent 17"
    "b Zdotbelow 1e92 Zecyrillic 417 Zedescendercyrillic 498 Zedieresiscyrillic 4de Zeta 396 Zhebrevecyrillic 4c1 Zhecyrillic 416 Zhedescendercyrillic 496 "
    "Zhedieresiscyrillic 4dc Zlinebelow 1e94 Zstroke 1b5 a 61 aacute e1 aadeva 906 aavowelsigndeva 93e abbreviationsigndeva 970 abreve 103 abreveacute 1eaf"
    " abrevecyrillic 4d1 abrevedotbelow 1eb7 abrevegrave 1eb1 abrevehookabove 1eb3 abrevetilde 1eb5 acaron 1ce acircle 24d0 acircumflex e2 acircumflexacute"
    " 1ea5 acircumflexdotbelow 1ead acircumflexgrave 1ea7 acircumflexhookabove 1ea9 acircumflextilde 1eab acute b4 acutebelowcmb 317 acutecmb 301 acutecomb"
    " 301 acutedeva 954 acutelowmod 2cf acutetonecmb 341 acyrillic 430 adblgrave 201 adeva 905 adieresis e4 adieresiscyrillic 4d3 adieresismacron 1df adotb"
    "elow 1ea1 adotmacron 1e1 ae e6 aeacute 1fd aemacron 1e3 afii00208 2015 afii08941 20a4 afii10017 410 afii10018 411 afii10019 412 afii10020 413 afii1002"
    "1 414 afii10022 415 afii10023 401 afii10024 416 afii10025 417 afii10026 418 afii10027 419 afii10028 41a afii10029 41b afii10030 41c afii10031 41d afii"
    "10032 41e afii10033 41f afii10034 420 afii10035 421 afii10036 422 afii10037 423 afii10038 424 afii10039 425 afii10040 426 afii10041 427 afii10042 428 "
    "afii10043 429 afii10044 42a afii10045 42b afii10046 42c afii10047 42d afii10048 42e afii10049 42f afii10050 490 afii10051 402 afii10052 403 afii10053 "
    "404 afii10054 405 afii10055 406 afii10056 407 afii10057 408 afii10058 409 afii10059 40a afii10060 40b afii10061 40c afii10062 40e afii10065 430 afii10"
    "066 431 afii10067 432 afii10068 433 afii10069 434 afii10070 435 afii10071 451 afii10072 436 afii10073 437 afii10074 438 afii10075 439 afii10076 43a af"
    "ii10077 43b afii10078 43c afii10079 43d afii10080 43e afii10081 43f afii10082 440 afii10083 441 afii10084 442 afii10085 443 afii10086 444 afii10087 44"
    "5 afii10088 446 afii10089 447 afii10090 448 afii10091 449 afii10092 44a afii10093 44b afii10094 44c afii10095 44d afii10096 44e afii10097 44f afii1009"
    "8 491 afii10099 452 afii10100 453 afii10101 454 afii10102 455 afii10103 456 afii10104 457 afii10105 458 afii10106 459 afii10107 45a afii10108 45b afii"
    "10109 45c afii10110 45e afii10145 40f afii10146 462 afii10147 472 afii10148 474 afii10193 45f afii10194 463 afii10195 473 afii10196 475 afii10846 4d9 "
    "afii299 200e afii300 200f afii301 200d afii57636 20aa afii57929 2bc afii61248 2105 afii61289 2113 afii61352 2116 afii61573 202c afii61574 202d afii615"
    "75 202e afii61664 200c afii64937 2bd agrave e0 ahookabove 1ea3 aideva 910 aiecyrillic 4d5 ainvertedbreve 203 aivowelsigndeva 948 aleph 2135 allequal 2"
    "24c alpha 3b1 alphatonos 3ac amacron 101 ampersand 26 angbracketleft 27e8 angbracketright 27e9 angle 2220 angleleft 2329 angleright 232a angstrom 212b"
    " anoteleia 387 anudattadeva 952 anusvaradeva 902 aogonek 105 aparen 249c apostrophemod 2bc approaches 2250 approxequal 2248 approxequalorimage 2252 ap"
    "proximatelyequal 2245 arc 2312 arighthalfring 1e9a aring e5 aringacute 1fb aringbelow 1e01 arrowboth 2194 arrowdashdown 21e3 arrowdashleft 21e0 arrowd"
    "ashright 21e2 arrowdashup 21e1 arrowdblboth 21d4 arrowdbldown 21d3 arrowdblleft 21d0 arrowdblright 21d2 arrowdblup 21d1 arrowdown 2193 arrowdownleft 2"
    "199 arrowdownright 2198 arrowdownwhite 21e9 arrowheaddownmod 2c5 arrowheadleftmod 2c2 arrowheadrightmod 2c3 arrowheadupmod 2c4 arrowleft 2190 arrowlef"
    "tdbl 21d0 arrowleftdblstroke 21cd arrowleftoverright 21c6 arrowleftwhite 21e6 arrowright 2192 arrowrightdblstroke 21cf arrowrightoverleft 21c4 arrowri"
    "ghtwhite 21e8 arrowtableft 21e4 arrowtabright 21e5 arrowup 2191 arrowupdn 2195 arrowupdnbse 21a8 arrowupdownbase 21a8 arrowupleft 2196 arrowupleftofdo"
    "wn 21c5 arrowupright 2197 arrowupwhite 21e7 asciicircum 5e asciitilde 7e asterisk 2a asteriskmath 2217 asterism 2042 asymptoticallyequal 2243 at 40 at"
    "ilde e3 audeva 914 auvowelsigndeva 94c avagrahadeva 93d b 62 backslash 5c badeva 92c bar 7c bardbl 2016 bcircle 24d1 bdotaccent 1e03 bdotbelow 1e05 be"
    "amedsixteenthnotes 266c because 2235 becyrillic 431 beta 3b2 betasymbolgreek 3d0 bhadeva 92d blackcircle 25cf blackdiamond 25c6 blacklowerlefttriangle"
    " 25e3 blackrectangle 25ac blacksmallsquare 25aa blacksmilingface 263b blacksquare 25a0 blackstar 2605 blackupperlefttriangle 25e4 blank 2423 blinebelo"
    "w 1e07 block 2588 bparen 249d braceleft 7b braceright 7d bracketleft 5b bracketright 5d breve 2d8 brevebelowcmb 32e brevecmb 306 breveinvertedbelowcmb"
    " 32f breveinvertedcmb 311 breveinverteddoublecmb 361 bridgebelowcmb 32a bridgeinvertedbelowcmb 33a brokenbar a6 bstroke 180 btopbar 183 bullet 2022 bu"
    "lletinverse 25d8 bulletoperator 2219 bullseye 25ce c 63 cacute 107 cadeva 91a candrabinducmb 310 candrabindudeva 901 capslock 21ea careof 2105 caron 2"
    "c7 caronbelowcmb 32c caroncmb 30c carriagereturn 21b5 ccaron 10d ccedilla e7 ccedillaacute 1e09 ccircle 24d2 ccircumflex 109 cdot 10b cdotaccent 10b c"
    "edilla b8 cedillacmb 327 ceilingleft 2308 ceilingright 2309 cent a2 centigrade 2103 chadeva 91b cheabkhasiancyrillic 4bd checyrillic 447 chedescenderc"
    "yrillic 4b7 chedieresiscyrillic 4f5 chekhakassiancyrillic 4cc chi 3c7 chook 188 circle 25cb circlemultiply 2297 circleot 2299 circleplus 2295 circumfl"
    "ex 2c6 circumflexbelowcmb 32d circumflexcmb 302 clear 2327 clickalveolar 1c2 clickdental 1c0 clicklateral 1c1 clickretroflex 1c3 club 2663 clubsuitbla"
    "ck 2663 clubsuitwhite 2667 colon 3a colonmonetary 20a1 colonsign 20a1 colontriangularhalfmod 2d1 colontriangularmod 2d0 comma 2c commaabovecmb 313 com"
    "maaboverightcmb 315 commareversedabovecmb 314 commareversedmod 2bd commaturnedabovecmb 312 commaturnedmod 2bb compass 263c congruent 2245 contourinteg"
    "ral 222e control 2303 controlDEL 7f copyright a9 cparen 249e cruzeiro 20a2 curlyand 22cf curlyor 22ce currency a4 d 64 dadeva 926 dagger 2020 daggerdb"
    "l 2021 danda 964 dblarrowleft 21d4 dblarrowright 21d2 dbldanda 965 dblgravecmb 30f dblintegral 222c dbllowline 2017 dbllowlinecmb 333 dbloverlinecmb 3"
    "3f dblprimemod 2ba dblverticalbar 2016 dcaron 10f dcedilla 1e11 dcircle 24d3 dcircumflexbelow 1e13 dcroat 111 ddadeva 921 dddhadeva 95c ddhadeva 922 d"
    "dotaccent 1e0b ddotbelow 1e0d decyrillic 434 degree b0 deicoptic 3ef deleteleft 232b deleteright 2326 delta 3b4 deltaturned 18d dhadeva 927 dialytikat"
    "onos 385 dialytikatonoscmb 344 diamond 2666 diamondsuitwhite 2662 dieresis a8 dieresisbelowcmb 324 dieresiscmb 308 dieresistonos 385 divide f7 divides"
    " 2223 divisionslash 2215 djecyrillic 452 dkshade 2593 dlinebelow 1e0f dmacron 111 dnblock 2584 dollar 24 dong 20ab dotaccent 2d9 dotaccentcmb 307 dotb"
    "elowcmb 323 dotbelowcomb 323 dotlessi 131 dotlessj 237 dotmath 22c5 dottedcircle 25cc downtackbelowcmb 31e downtackmod 2d5 dparen 249f dtopbar 18c dz "
    "1f3 dzcaron 1c6 dzeabkhasiancyrillic 4e1 dzecyrillic 455 dzhecyrillic 45f e 65 eacute e9 earth 2641 ebreve 115 ecandradeva 90d ecandravowelsigndeva 94"
    "5 ecaron 11b ecedillabreve 1e1d ecircle 24d4 ecircumflex ea ecircumflexacute 1ebf ecircumflexbelow 1e19 ecircumflexdotbelow 1ec7 ecircumflexgrave 1ec1"
    " ecircumflexhookabove 1ec3 ecircumflextilde 1ec5 ecyrillic 454 edblgrave 205 edeva 90f edieresis eb edot 117 edotaccent 117 edotbelow 1eb9 efcyrillic "
    "444 egrave e8 ehookabove 1ebb eight 38 eightcircle 2467 eightdeva 96e eighteencircle 2471 eighteenparen 2485 eighteenperiod 2499 eighthnotebeamed 266b"
    " eightinferior 2088 eightparen 247b eightperiod 248f eightroman 2177 eightsuperior 2078 einvertedbreve 207 eiotifiedcyrillic 465 elcyrillic 43b elemen"
    "t 2208 elevencircle 246a elevenparen 247e elevenperiod 2492 elevenroman 217a ellipsis 2026 ellipsisvertical 22ee emacron 113 emacronacute 1e17 emacron"
    "grave 1e15 emcyrillic 43c emdash 2014 emptyset 2205 encyrillic 43d endash 2013 endescendercyrillic 4a3 eng 14b enghecyrillic 4a5 enhookcyrillic 4c8 en"
    "space 2002 eogonek 119 eparen 24a0 epsilon 3b5 epsilon1 3f5 epsilontonos 3ad equal 3d equalsuperior 207c equivalence 2261 ercyrillic 440 ereversedcyri"
    "llic 44d escyrillic 441 esdescendercyrillic 4ab eshortdeva 90e eshortvowelsigndeva 946 eshreversedloop 1aa estimated 212e eta 3b7 etatonos 3ae eth f0 "
    "etilde 1ebd etildebelow 1e1b eturned 1dd euro 20ac evowelsigndeva 947 exclam 21 exclamdbl 203c exclamdown a1 existential 2203 ezhcaron 1ef ezhreversed"
    " 1b9 ezhtail 1ba f 66 fadeva 95e fahrenheit 2109 fcircle 24d5 fdotaccent 1e1f feicoptic 3e5 female 2640 ff fb00 ffi fb03 ffl fb04 fi fb01 fifteencircl"
    "e 246e fifteenparen 2482 fifteenperiod 2496 figuredash 2012 filledbox 25a0 filledrect 25ac firsttonechinese 2c9 fisheye 25c9 fitacyrillic 473 five 35 "
    "fivecircle 2464 fivedeva 96b fiveeighths 215d fiveinferior 2085 fiveparen 2478 fiveperiod 248c fiveroman 2174 fivesuperior 2075 fl fb02 floorleft 230a"
    " floorright 230b florin 192 follows 227b forall 2200 four 34 fourcircle 2463 fourdeva 96a fourinferior 2084 fourparen 2477 fourperiod 248b fourroman 2"
    "173 foursuperior 2074 fourteencircle 246d fourteenparen 2481 fourteenperiod 2495 fourthtonechinese 2cb fparen 24a1 fraction 2044 franc 20a3 g 67 gacut"
    "e 1f5 gadeva 917 gamma 3b3 gammasuperior 2e0 gangiacoptic 3eb gbreve 11f gcaron 1e7 gcedilla 123 gcircle 24d6 gcircumflex 11d gcommaaccent 123 gdot 12"
    "1 gdotaccent 121 gecyrillic 433 geometricallyequal 2251 germandbls df ghadeva 918 ghemiddlehookcyrillic 495 ghestrokecyrillic 493 gheupturncyrillic 49"
    "1 ghhadeva 95a gjecyrillic 453 glottalinvertedstroke 1be glottalstopmod 2c0 glottalstopreversedmod 2c1 gmacron 1e21 gparen 24a2 gradient 2207 grave 60"
    " gravebelowcmb 316 gravecmb 300 gravecomb 300 gravedeva 953 gravelowmod 2ce gravetonecmb 340 greater 3e greaterequal 2265 greaterequalorless 22db grea"
    "terorequalslant 2a7e greaterorequivalent 2273 greaterorless 2277 greateroverequal 2267 gstroke 1e5 guillemotleft ab guillemotright bb guilsinglleft 20"
    "39 guilsinglright 203a h 68 haabkhasiancyrillic 4a9 hadescendercyrillic 4b3 hadeva 939 hardsigncyrillic 44a harpoonleftbarbup 21bc harpoonrightbarbup "
    "21c0 hbar 127 hbrevebelow 1e2b hcedilla 1e29 hcircle 24d7 hcircumflex 125 hdieresis 1e27 hdotaccent 1e23 hdotbelow 1e25 heart 2665 heartsuitblack 2665"
    " heartsuitwhite 2661 hhooksuperior 2b1 hlinebelow 1e96 hookabovecomb 309 hookcmb 309 hookretroflexbelowcmb 322 horicoptic 3e9 horizontalbar 2015 hornc"
    "mb 31b hotsprings 2668 house 2302 hparen 24a3 hsuperior 2b0 hungarumlaut 2dd hungarumlautcmb 30b hv 195 hyphen 2d hyphentwo 2010 i 69 iacute ed iacyri"
    "llic 44f ibreve 12d icaron 1d0 icircle 24d8 icircumflex ee icyrillic 456 idblgrave 209 ideva 907 idieresis ef idieresisacute 1e2f idieresiscyrillic 4e"
    "5 idotbelow 1ecb iebrevecyrillic 4d7 iecyrillic 435 igrave ec ihookabove 1ec9 iicyrillic 438 iideva 908 iinvertedbreve 20b iishortcyrillic 439 iivowel"
    "signdeva 940 ij 133 ilde 2dc imacron 12b imacroncyrillic 4e3 increment 2206 infinity 221e integral 222b integralbottom 2321 integralbt 2321 integralto"
    "p 2320 integraltp 2320 intersection 2229 invbullet 25d8 invcircle 25d9 invsmileface 263b iocyrillic 451 iogonek 12f iota 3b9 iotadieresis 3ca iotadier"
    "esistonos 390 iotatonos 3af iparen 24a4 itilde 129 itildebelow 1e2d iucyrillic 44e ivowelsigndeva 93f izhitsacyrillic 475 j 6a jadeva 91c jcaron 1f0 j"
    "circle 24d9 jcircumflex 135 jecyrillic 458 jhadeva 91d jparen 24a5 jsuperior 2b2 k 6b kabashkircyrillic 4a1 kacute 1e31 kacyrillic 43a kadescendercyri"
    "llic 49b kadeva 915 kahookcyrillic 4c4 kappa 3ba kappasymbolgreek 3f0 kastrokecyrillic 49f kcaron 1e9 kcedilla 137 kcircle 24da kcommaaccent 137 kdotb"
    "elow 1e33 kgreenlandic 138 khacyrillic 445 khadeva 916 kheicoptic 3e7 khhadeva 959 khook 199 kjecyrillic 45c klinebelow 1e35 koppacyrillic 481 koronis"
    "cmb 343 kparen 24a6 ksicyrillic 46f l 6c lacute 13a ladeva 932 lambda 3bb lambdastroke 19b largecircle 25ef latticetop 22a4 lbar 19a lcaron 13e lcedil"
    "la 13c lcircle 24db lcircumflexbelow 1e3d lcommaaccent 13c ldot 140 ldotaccent 140 ldotbelow 1e37 ldotbelowmacron 1e39 leftangleabovecmb 31a lefttackb"
    "elowcmb 318 less 3c lessequal 2264 lessequalorgreater 22da lessorequalslant 2a7d lessorequivalent 2272 lessorgreater 2276 lessoverequal 2266 lfblock 2"
    "58c lira 20a4 lj 1c9 ljecyrillic 459 lladeva 933 llinebelow 1e3b llladeva 934 llvocalicdeva 961 llvocalicvowelsigndeva 963 logicaland 2227 logicalnot "
    "ac logicalnotreversed 2310 logicalor 2228 longs 17f lowlinecmb 332 lozenge 25ca lparen 24a7 lslash 142 lsquare 2113 ltshade 2591 lvocalicdeva 90c lvoc"
    "alicvowelsigndeva 962 m 6d macron af macronbelowcmb 331 macroncmb 304 macronlowmod 2cd macute 1e3f madeva 92e male 2642 mapsto 21a6 mars 2642 mcircle "
    "24dc mdotaccent 1e41 mdotbelow 1e43 middot b7 minus 2212 minusbelowcmb 320 minuscircle 2296 minusmod 2d7 minusplus 2213 minute 2032 mparen 24a8 mu b5 "
    "mu1 b5 muchgreater 226b muchless 226a mugreek 3bc multiply d7 musicalnote 266a musicalnotedbl 266b musicflatsign 266d musicsharpsign 266f n 6e nabla 2"
    "207 nacute 144 nadeva 928 napostrophe 149 nbspace a0 ncaron 148 ncedilla 146 ncircle 24dd ncircumflexbelow 1e4b ncommaaccent 146 ndotaccent 1e45 ndotb"
    "elow 1e47 negationslash 338 newsheqelsign 20aa ngadeva 919 nine 39 ninecircle 2468 ninedeva 96f nineinferior 2089 nineparen 247c nineperiod 2490 niner"
    "oman 2178 ninesuperior 2079 nineteencircle 2472 nineteenparen 2486 nineteenperiod 249a nj 1cc njecyrillic 45a nlegrightlong 19e nlinebelow 1e49 nnadev"
    "a 923 nnnadeva 929 nonbreakingspace a0 notcontains 220c notelement 2209 notelementof 2209 notequal 2260 notgreater 226f notgreaternorequal 2271 notgre"
    "aternorless 2279 notidentical 2262 notless 226e notlessnorequal 2270 notparallel 2226 notprecedes 2280 notsubset 2284 notsucceeds 2281 notsuperset 228"
    "5 nparen 24a9 nsuperior 207f ntilde f1 nu 3bd nuktadeva 93c numbersign 23 numeralsigngreek 374 numeralsignlowergreek 375 numero 2116 nyadeva 91e o 6f "
    "oacute f3 obarredcyrillic 4e9 obreve 14f ocandradeva 911 ocandravowelsigndeva 949 ocaron 1d2 ocircle 24de ocircumflex f4 ocircumflexacute 1ed1 ocircum"
    "flexdotbelow 1ed9 ocircumflexgrave 1ed3 ocircumflexhookabove 1ed5 ocircumflextilde 1ed7 ocyrillic 43e odblacute 151 odblgrave 20d odeva 913 odieresis "
    "f6 odieresiscyrillic 4e7 odotbelow 1ecd oe 153 ogonek 2db ogonekcmb 328 ograve f2 ohookabove 1ecf ohorn 1a1 ohornacute 1edb ohorndotbelow 1ee3 ohorngr"
    "ave 1edd ohornhookabove 1edf ohorntilde 1ee1 ohungarumlaut 151 oi 1a3 oinvertedbreve 20f omacron 14d omacronacute 1e53 omacrongrave 1e51 omdeva 950 om"
    "ega 3c9 omega1 3d6 omegacyrillic 461 omegaroundcyrillic 47b omegatitlocyrillic 47d omegatonos 3ce omicron 3bf omicrontonos 3cc one 31 onecircle 2460 o"
    "nedeva 967 onedotenleader 2024 oneeighth 215b onehalf bd oneinferior 2081 oneparen 2474 oneperiod 2488 onequarter bc oneroman 2170 onesuperior b9 onet"
    "hird 2153 oogonek 1eb oogonekmacron 1ed oparen 24aa openbullet 25e6 option 2325 ordfeminine aa ordmasculine ba orthogonal 221f oshortdeva 912 oshortvo"
    "welsigndeva 94a oslash f8 oslashacute 1ff ostrokeacute 1ff otcyrillic 47f otilde f5 otildeacute 1e4d otildedieresis 1e4f overline 203e overlinecmb 305"
    " overscore af ovowelsigndeva 94b owner 220b p 70 pacute 1e55 padeva 92a pagedown 21df pageup 21de palochkacyrillic 4c0 paragraph b6 parallel 2225 pare"
    "nleft 28 parenleftinferior 208d parenleftsuperior 207d parenright 29 parenrightinferior 208e parenrightsuperior 207e partialdiff 2202 pcircle 24df pdo"
    "taccent 1e57 pecyrillic 43f pemiddlehookcyrillic 4a7 percent 25 period 2e periodcentered b7 perispomenigreekcmb 342 perpendicular 22a5 perthousand 203"
    "0 peseta 20a7 phadeva 92b phi 3c6 phi1 3d5 phisymbolgreek 3d5 phook 1a5 pi 3c0 pisymbolgreek 3d6 plus 2b plusbelowcmb 31f pluscircle 2295 plusminus b1"
    " plusmod 2d6 plussuperior 207a pointingindexdownwhite 261f pointingindexleftwhite 261c pointingindexupwhite 261d pparen 24ab precedes 227a prescriptio"
    "n 211e primemod 2b9 primereversed 2035 product 220f projective 2305 propellor 2318 propersubset 2282 propersuperset 2283 proportion 2237 proportional "
    "221d psi 3c8 psicyrillic 471 q 71 qadeva 958 qcircle 24e0 qparen 24ac quarternote 2669 question 3f questiondown bf questiongreek 37e quotedbl 22 quote"
    "dblbase 201e quotedblleft 201c quotedblright 201d quoteleft 2018 quoteleftreversed 201b quotereversed 201b quoteright 2019 quoterightn 149 quotesinglb"
    "ase 201a quotesingle 27 r 72 racute 155 radeva 930 radical 221a ratio 2236 rcaron 159 rcedilla 157 rcircle 24e1 rcommaaccent 157 rdblgrave 211 rdotacc"
    "ent 1e59 rdotbelow 1e5b rdotbelowmacron 1e5d referencemark 203b reflexsubset 2286 reflexsuperset 2287 registered ae reversedtilde 223d revlogicalnot 2"
    "310 rhadeva 95d rho 3c1 rho1 3f1 rhookturnedsuperior 2b5 rhosymbolgreek 3f1 rhotichookmod 2de rightangle 221f righttackbelowcmb 319 righttriangle 22bf"
    " ring 2da ringbelowcmb 325 ringcmb 30a ringhalfleft 2bf ringhalfleftbelowcmb 31c ringhalfleftcentered 2d3 ringhalfright 2be ringhalfrightbelowcmb 339 "
    "ringhalfrightcentered 2d2 rinvertedbreve 213 rlinebelow 1e5f rparen 24ad rradeva 931 rrvocalicdeva 960 rrvocalicvowelsigndeva 944 rtblock 2590 rturned"
    "superior 2b4 rvocalicdeva 90b rvocalicvowelsigndeva 943 s 73 sacute 15b sacutedotaccent 1e65 sadeva 938 scaron 161 scarondotaccent 1e67 scedilla 15f s"
    "chwacyrillic 4d9 schwadieresiscyrillic 4db scircle 24e2 scircumflex 15d scommaaccent 219 sdotaccent 1e61 sdotbelow 1e63 sdotbelowdotaccent 1e69 seagul"
    "lbelowcmb 33c second 2033 secondtonechinese 2ca section a7 semicolon 3b seven 37 sevencircle 2466 sevendeva 96d seveneighths 215e seveninferior 2087 s"
    "evenparen 247a sevenperiod 248e sevenroman 2176 sevensuperior 2077 seventeencircle 2470 seventeenparen 2484 seventeenperiod 2498 sfthyphen ad shacyril"
    "lic 448 shade 2592 shadedark 2593 shadelight 2591 shademedium 2592 shadeva 936 shchacyrillic 449 sheicoptic 3e3 sheqel 20aa sheqelhebrew 20aa shhacyri"
    "llic 4bb shimacoptic 3ed sigma 3c3 sigma1 3c2 sigmafinal 3c2 sigmalunatesymbolgreek 3f2 similar 223c six 36 sixcircle 2465 sixdeva 96c sixinferior 208"
    "6 sixparen 2479 sixperiod 248d sixroman 2175 sixsuperior 2076 sixteencircle 246f sixteenparen 2483 sixteenperiod 2497 slash 2f slong 17f slongdotaccen"
    "t 1e9b smileface 263a softhyphen ad softsigncyrillic 44c soliduslongoverlaycmb 338 solidusshortoverlaycmb 337 space 20 spacehackarabic 20 spade 2660 s"
    "padesuitblack 2660 spadesuitwhite 2664 sparen 24ae square 25a1 squarebelowcmb 33b squarehorizontalfill 25a4 squareverticalfill 25a5 ssadeva 937 star 2"
    "2c6 sterling a3 strokelongoverlaycmb 336 strokeshortoverlaycmb 335 subset 2282 subsetnotequal 228a subsetorequal 2286 succeeds 227b suchthat 220b summ"
    "ation 2211 sun 263c superset 2283 supersetnotequal 228b supersetorequal 2287 t 74 tackdown 22a4 tackleft 22a3 tadeva 924 tau 3c4 tbar 167 tcaron 165 t"
    "cedilla 163 tcircle 24e3 tcircumflexbelow 1e71 tcommaaccent 163 tdieresis 1e97 tdotaccent 1e6b tdotbelow 1e6d tecyrillic 442 tedescendercyrillic 4ad t"
    "elephone 2121 telephoneblack 260e tencircle 2469 tenparen 247d tenperiod 2491 tenroman 2179 tetsecyrillic 4b5 thadeva 925 thereexists 2203 therefore 2"
    "234 theta 3b8 theta1 3d1 thetasymbolgreek 3d1 thirteencircle 246c thirteenparen 2480 thirteenperiod 2494 thook 1ad thorn fe thousandcyrillic 482 three"
    " 33 threecircle 2462 threedeva 969 threeeighths 215c threeinferior 2083 threeparen 2476 threeperiod 248a threequarters be threeroman 2172 threesuperio"
    "r b3 tilde 2dc tildebelowcmb 330 tildecmb 303 tildecomb 303 tildedoublecmb 360 tildeoperator 223c tildeoverlaycmb 334 tildeverticalcmb 33e timescircle"
    " 2297 titlocyrilliccmb 483 tlinebelow 1e6f tonebarextrahighmod 2e5 tonebarextralowmod 2e9 tonebarhighmod 2e6 tonebarlowmod 2e8 tonebarmidmod 2e7 tonef"
    "ive 1bd tonesix 185 tonetwo 1a8 tonos 384 tpalatalhook 1ab tparen 24af trademark 2122 triagdn 25bc triaglf 25c4 triagrt 25ba triagup 25b2 tsecyrillic "
    "446 tshecyrillic 45b ttadeva 91f tthadeva 920 turnstileleft 22a2 twelvecircle 246b twelveparen 247f twelveperiod 2493 twelveroman 217b twentycircle 24"
    "73 twentyparen 2487 twentyperiod 249b two 32 twocircle 2461 twodeva 968 twodotenleader 2025 twodotleader 2025 twoinferior 2082 twoparen 2475 twoperiod"
    " 2489 tworoman 2171 twostroke 1bb twosuperior b2 twothirds 2154 u 75 uacute fa ubreve 16d ucaron 1d4 ucircle 24e4 ucircumflex fb ucircumflexbelow 1e77"
    " ucyrillic 443 udattadeva 951 udblacute 171 udblgrave 215 udeva 909 udieresis fc udieresisacute 1d8 udieresisbelow 1e73 udieresiscaron 1da udieresiscy"
    "rillic 4f1 udieresisgrave 1dc udieresismacron 1d6 udotbelow 1ee5 ugrave f9 uhookabove 1ee7 uhorn 1b0 uhornacute 1ee9 uhorndotbelow 1ef1 uhorngrave 1ee"
    "b uhornhookabove 1eed uhorntilde 1eef uhungarumlaut 171 uhungarumlautcyrillic 4f3 uinvertedbreve 217 ukcyrillic 479 umacron 16b umacroncyrillic 4ef um"
    "acrondieresis 1e7b underscore 5f underscoredbl 2017 union 222a universal 2200 uogonek 173 uparen 24b0 upblock 2580 upsilon 3c5 upsilondieresis 3cb ups"
    "ilondieresistonos 3b0 upsilontonos 3cd uptackbelowcmb 31d uptackmod 2d4 uring 16f ushortcyrillic 45e ustraightcyrillic 4af utilde 169 utildeacute 1e79"
    " utildebelow 1e75 uudeva 90a uuvowelsigndeva 942 uvowelsigndeva 941 v 76 vadeva 935 vcircle 24e5 vdotbelow 1e7f vecyrillic 432 venus 2640 verticalbar "
    "7c verticallineabovecmb 30d verticallinebelowcmb 329 verticallinelowmod 2cc verticallinemod 2c8 viramadeva 94d visargadeva 903 visiblespace 20 vparen "
    "24b1 vtilde 1e7d w 77 wacute 1e83 wcircle 24e6 wcircumflex 175 wdieresis 1e85 wdotaccent 1e87 wdotbelow 1e89 weierstrass 2118 wgrave 1e81 whitebullet "
    "25e6 whitecircle 25cb whitecircleinverse 25d9 whitediamond 25c7 whitesmallsquare 25ab whitesmilingface 263a whitesquare 25a1 whitestar 2606 whitetelep"
    "hone 260f won 20a9 wparen 24b2 wring 1e98 wsuperior 2b7 wynn 1bf x 78 xabovecmb 33d xcircle 24e7 xdieresis 1e8d xdotaccent 1e8b xi 3be xparen 24b3 xsu"
    "perior 2e3 y 79 yacute fd yadeva 92f yatcyrillic 463 ycircle 24e8 ycircumflex 177 ydieresis ff ydotaccent 1e8f ydotbelow 1ef5 yen a5 yericyrillic 44b "
    "yerudieresiscyrillic 4f9 ygrave 1ef3 yhook 1b4 yhookabove 1ef7 yicyrillic 457 yinyang 262f yotgreek 3f3 yparen 24b4 ypogegrammeni 37a ypogegrammenigre"
    "ekcmb 345 yr 1a6 yring 1e99 ysuperior 2b8 ytilde 1ef9 yusbigcyrillic 46b yusbigiotifiedcyrillic 46d yuslittlecyrillic 467 yyadeva 95f z 7a zacute 17a "
    "zadeva 95b zcaron 17e zcircle 24e9 zcircumflex 1e91 zdot 17c zdotaccent 17c zdotbelow 1e93 zecyrillic 437 zedescendercyrillic 499 zedieresiscyrillic 4"
    "df zero 30 zerodeva 966 zeroinferior 2080 zerosuperior 2070 zerowidthnonjoiner 200c zerowidthspace 200b zeta 3b6 zhebrevecyrillic 4c2 zhecyrillic 436 "
    "zhedescendercyrillic 497 zhedieresiscyrillic 4dd zlinebelow 1e95 zparen 24b5 zstroke 1b6";

const char kCffNames[] =  // the standard strings of CFF fonts, by number
    ".notdef space exclam quotedbl numbersign dollar percent ampersand quoteright parenleft parenright asterisk plus comma hyphen period slash zero one two"
    " three four five six seven eight nine colon semicolon less equal greater question at A B C D E F G H I J K L M N O P Q R S T U V W X Y Z bracketleft b"
    "ackslash bracketright asciicircum underscore quoteleft a b c d e f g h i j k l m n o p q r s t u v w x y z braceleft bar braceright asciitilde exclamd"
    "own cent sterling fraction yen florin section currency quotesingle quotedblleft guillemotleft guilsinglleft guilsinglright fi fl endash dagger daggerd"
    "bl periodcentered paragraph bullet quotesinglbase quotedblbase quotedblright guillemotright ellipsis perthousand questiondown grave acute circumflex t"
    "ilde macron breve dotaccent dieresis ring cedilla hungarumlaut ogonek caron emdash AE ordfeminine Lslash Oslash OE ordmasculine ae dotlessi lslash osl"
    "ash oe germandbls onesuperior logicalnot mu trademark Eth onehalf plusminus Thorn onequarter divide brokenbar degree thorn threequarters twosuperior r"
    "egistered minus eth multiply threesuperior copyright Aacute Acircumflex Adieresis Agrave Aring Atilde Ccedilla Eacute Ecircumflex Edieresis Egrave Iac"
    "ute Icircumflex Idieresis Igrave Ntilde Oacute Ocircumflex Odieresis Ograve Otilde Scaron Uacute Ucircumflex Udieresis Ugrave Yacute Ydieresis Zcaron "
    "aacute acircumflex adieresis agrave aring atilde ccedilla eacute ecircumflex edieresis egrave iacute icircumflex idieresis igrave ntilde oacute ocircu"
    "mflex odieresis ograve otilde scaron uacute ucircumflex udieresis ugrave yacute ydieresis zcaron exclamsmall Hungarumlautsmall dollaroldstyle dollarsu"
    "perior ampersandsmall Acutesmall parenleftsuperior parenrightsuperior twodotenleader onedotenleader zerooldstyle oneoldstyle twooldstyle threeoldstyle"
    " fouroldstyle fiveoldstyle sixoldstyle sevenoldstyle eightoldstyle nineoldstyle commasuperior threequartersemdash periodsuperior questionsmall asuperi"
    "or bsuperior centsuperior dsuperior esuperior isuperior lsuperior msuperior nsuperior osuperior rsuperior ssuperior tsuperior ff ffi ffl parenleftinfe"
    "rior parenrightinferior Circumflexsmall hyphensuperior Gravesmall Asmall Bsmall Csmall Dsmall Esmall Fsmall Gsmall Hsmall Ismall Jsmall Ksmall Lsmall "
    "Msmall Nsmall Osmall Psmall Qsmall Rsmall Ssmall Tsmall Usmall Vsmall Wsmall Xsmall Ysmall Zsmall colonmonetary onefitted rupiah Tildesmall exclamdown"
    "small centoldstyle Lslashsmall Scaronsmall Zcaronsmall Dieresissmall Brevesmall Caronsmall Dotaccentsmall Macronsmall figuredash hypheninferior Ogonek"
    "small Ringsmall Cedillasmall questiondownsmall oneeighth threeeighths fiveeighths seveneighths onethird twothirds zerosuperior foursuperior fivesuperi"
    "or sixsuperior sevensuperior eightsuperior ninesuperior zeroinferior oneinferior twoinferior threeinferior fourinferior fiveinferior sixinferior seven"
    "inferior eightinferior nineinferior centinferior dollarinferior periodinferior commainferior Agravesmall Aacutesmall Acircumflexsmall Atildesmall Adie"
    "resissmall Aringsmall AEsmall Ccedillasmall Egravesmall Eacutesmall Ecircumflexsmall Edieresissmall Igravesmall Iacutesmall Icircumflexsmall Idieresis"
    "small Ethsmall Ntildesmall Ogravesmall Oacutesmall Ocircumflexsmall Otildesmall Odieresissmall OEsmall Oslashsmall Ugravesmall Uacutesmall Ucircumflex"
    "small Udieresissmall Yacutesmall Thornsmall Ydieresissmall 001.000 001.001 001.002 001.003 Black Bold Book Light Medium Regular Roman Semibold";

const uint16_t kStandard[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x2019, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47,
    0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F,
    0x2018, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77,
    0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xA1, 0xA2, 0xA3, 0x2044, 0xA5, 0x192, 0xA7,
    0xA4, 0x27, 0x201C, 0xAB, 0x2039, 0x203A, 0xFB01, 0xFB02, 0, 0x2013, 0x2020, 0x2021, 0xB7, 0, 0xB6, 0x2022, 0x201A, 0x201E, 0x201D, 0xBB, 0x2026, 0x2030, 0, 0xBF,
    0, 0x60, 0xB4, 0x2C6, 0x2DC, 0xAF, 0x2D8, 0x2D9, 0xA8, 0, 0x2DA, 0xB8, 0, 0x2DD, 0x2DB, 0x2C7, 0x2014, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC6, 0, 0xAA, 0, 0, 0, 0, 0x141, 0xD8, 0x152, 0xBA, 0, 0, 0, 0,
    0, 0xE6, 0, 0, 0, 0x131, 0, 0, 0x142, 0xF8, 0x153, 0xDF, 0, 0, 0, 0};
const uint16_t kMacRoman[256] = {
    0, 0xD0, 0xF0, 0x141, 0x142, 0x160, 0x161, 0xDD, 0xFD, 0, 0, 0xDE, 0xFE, 0, 0x17D, 0x17E, 0, 0, 0, 0, 0, 0xBD, 0xBC, 0xB9,
    0xBE, 0xB3, 0xB2, 0xA6, 0x2212, 0xD7, 0, 0, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47,
    0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F,
    0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77,
    0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0, 0xC4, 0xC5, 0xC7, 0xC9, 0xD1, 0xD6, 0xDC, 0xE1, 0xE0, 0xE2, 0xE4, 0xE3, 0xE5, 0xE7, 0xE9, 0xE8,
    0xEA, 0xEB, 0xED, 0xEC, 0xEE, 0xEF, 0xF1, 0xF3, 0xF2, 0xF4, 0xF6, 0xF5, 0xFA, 0xF9, 0xFB, 0xFC, 0x2020, 0xB0, 0xA2, 0xA3, 0xA7, 0x2022, 0xB6, 0xDF,
    0xAE, 0xA9, 0x2122, 0xB4, 0xA8, 0x2260, 0xC6, 0xD8, 0x221E, 0xB1, 0x2264, 0x2265, 0xA5, 0xB5, 0x2202, 0x2211, 0x220F, 0x3C0, 0x222B, 0xAA, 0xBA, 0x2126, 0xE6, 0xF8,
    0xBF, 0xA1, 0xAC, 0x221A, 0x192, 0x2248, 0x2206, 0xAB, 0xBB, 0x2026, 0xA0, 0xC0, 0xC3, 0xD5, 0x152, 0x153, 0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0xF7, 0x25CA,
    0xFF, 0x178, 0x2044, 0xA4, 0x2039, 0x203A, 0xFB01, 0xFB02, 0x2021, 0xB7, 0x201A, 0x201E, 0x2030, 0xC2, 0xCA, 0xC1, 0xCB, 0xC8, 0xCD, 0xCE, 0xCF, 0xCC, 0xD3, 0xD4,
    0xF8FF, 0xD2, 0xDA, 0xDB, 0xD9, 0x131, 0x2C6, 0x2DC, 0xAF, 0x2D8, 0x2D9, 0x2DA, 0xB8, 0x2DD, 0x2DB, 0x2C7};
const uint16_t kWinAnsi[256] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
    0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47,
    0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F,
    0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77,
    0x78, 0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x7E, 0x7F, 0x20AC, 0x2022, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x2022, 0x17D, 0x2022,
    0x2022, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x2022, 0x17E, 0x178, 0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7,
    0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xB0, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF,
    0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF, 0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7,
    0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF,
    0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF};
const uint16_t kSymbol[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0x20, 0x21, 0x2200, 0x23, 0x2203, 0x25, 0x26, 0x220B, 0x28, 0x29, 0x2217, 0x2B, 0x2C, 0x2212, 0x2E, 0x2F,
    0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x2245, 0x391, 0x392, 0x3A7, 0x2206, 0x395, 0x3A6, 0x393,
    0x397, 0x399, 0x3D1, 0x39A, 0x39B, 0x39C, 0x39D, 0x39F, 0x3A0, 0x398, 0x3A1, 0x3A3, 0x3A4, 0x3A5, 0x3C2, 0x2126, 0x39E, 0x3A8, 0x396, 0x5B, 0x2234, 0x5D, 0x22A5, 0x5F,
    0xF8E5, 0x3B1, 0x3B2, 0x3C7, 0x3B4, 0x3B5, 0x3C6, 0x3B3, 0x3B7, 0x3B9, 0x3D5, 0x3BA, 0x3BB, 0xB5, 0x3BD, 0x3BF, 0x3C0, 0x3B8, 0x3C1, 0x3C3, 0x3C4, 0x3C5, 0x3D6, 0x3C9,
    0x3BE, 0x3C8, 0x3B6, 0x7B, 0x7C, 0x7D, 0x223C, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x20AC, 0x3D2, 0x2032, 0x2264, 0x2044, 0x221E, 0x192, 0x2663,
    0x2666, 0x2665, 0x2660, 0x2194, 0x2190, 0x2191, 0x2192, 0x2193, 0xB0, 0xB1, 0x2033, 0x2265, 0xD7, 0x221D, 0x2202, 0x2022, 0xF7, 0x2260, 0x2261, 0x2248, 0x2026, 0xF8E6, 0xF8E7, 0x21B5,
    0x2135, 0x2111, 0x211C, 0x2118, 0x2297, 0x2295, 0x2205, 0x2229, 0x222A, 0x2283, 0x2287, 0x2284, 0x2282, 0x2286, 0x2208, 0x2209, 0x2220, 0x2207, 0xF6DA, 0xF6D9, 0xF6DB, 0x220F, 0x221A, 0x22C5,
    0xAC, 0x2227, 0x2228, 0x21D4, 0x21D0, 0x21D1, 0x21D2, 0x21D3, 0x25CA, 0x2329, 0xF8E8, 0xF8E9, 0xF8EA, 0x2211, 0xF8EB, 0xF8EC, 0xF8ED, 0xF8EE, 0xF8EF, 0xF8F0, 0xF8F1, 0xF8F2, 0xF8F3, 0xF8F4,
    0, 0x232A, 0x222B, 0x2320, 0xF8F5, 0x2321, 0xF8F6, 0xF8F7, 0xF8F8, 0xF8F9, 0xF8FA, 0xF8FB, 0xF8FC, 0xF8FD, 0xF8FE, 0};

// letters 32 to 126 of Helvetica and Times
const uint16_t kHelvetica[95] = {
    0x116, 0x116, 0x163, 0x22C, 0x22C, 0x379, 0x29B, 0xDE, 0x14D, 0x14D, 0x185, 0x248, 0x116, 0x14D, 0x116, 0x116, 0x22C, 0x22C, 0x22C, 0x22C, 0x22C, 0x22C, 0x22C, 0x22C,
    0x22C, 0x22C, 0x116, 0x116, 0x248, 0x248, 0x248, 0x22C, 0x3F7, 0x29B, 0x29B, 0x2D2, 0x2D2, 0x29B, 0x263, 0x30A, 0x2D2, 0x116, 0x1F4, 0x29B, 0x22C, 0x341, 0x2D2, 0x30A,
    0x29B, 0x30A, 0x2D2, 0x29B, 0x263, 0x2D2, 0x29B, 0x3B0, 0x29B, 0x29B, 0x263, 0x116, 0x116, 0x116, 0x1D5, 0x22C, 0xDE, 0x22C, 0x22C, 0x1F4, 0x22C, 0x22C, 0x116, 0x22C,
    0x22C, 0xDE, 0xDE, 0x1F4, 0xDE, 0x341, 0x22C, 0x22C, 0x22C, 0x22C, 0x14D, 0x1F4, 0x116, 0x22C, 0x1F4, 0x2D2, 0x1F4, 0x1F4, 0x1F4, 0x14E, 0x104, 0x14E, 0x248};
const uint16_t kTimes[95] = {
    0xFA, 0x14D, 0x198, 0x1F4, 0x1F4, 0x341, 0x30A, 0x14D, 0x14D, 0x14D, 0x1F4, 0x234, 0xFA, 0x14D, 0xFA, 0x116, 0x1F4, 0x1F4, 0x1F4, 0x1F4, 0x1F4, 0x1F4, 0x1F4, 0x1F4,
    0x1F4, 0x1F4, 0x116, 0x116, 0x234, 0x234, 0x234, 0x1BC, 0x399, 0x2D2, 0x29B, 0x29B, 0x2D2, 0x263, 0x22C, 0x2D2, 0x2D2, 0x14D, 0x185, 0x2D2, 0x263, 0x379, 0x2D2, 0x2D2,
    0x22C, 0x2D2, 0x29B, 0x22C, 0x263, 0x2D2, 0x2D2, 0x3B0, 0x2D2, 0x2D2, 0x263, 0x14D, 0x116, 0x14D, 0x1D5, 0x1F4, 0x14D, 0x1BC, 0x1F4, 0x1BC, 0x1F4, 0x1BC, 0x14D, 0x1F4,
    0x1F4, 0x116, 0x116, 0x1F4, 0x116, 0x30A, 0x1F4, 0x1F4, 0x1F4, 0x1F4, 0x14D, 0x185, 0x116, 0x1F4, 0x1F4, 0x2D2, 0x1F4, 0x1F4, 0x1BC, 0x1E0, 0xC8, 0x1E0, 0x21D};

}  // namespace pdf
