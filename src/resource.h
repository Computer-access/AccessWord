#ifndef RESOURCE_H
#define RESOURCE_H

#define APP_VERSION_STR  "3.7.0"
#define APP_VERSION_W    L"3.7.0"
#define APP_VERSION_NUM  3,7,0,0

#define IDI_APP          1
#define IDR_APPKIND      2   /* which of the four programs this is, see apps.h */
#define IDR_MAINMENU     100
#define IDR_ACCEL        101

/* dialogs */
#define IDD_PROMPT       200
#define IDD_PAGESETUP    210
#define IDD_CHART        220
#define IDD_NOTE         230
#define IDD_LIST         240
#define IDD_FIND         250
#define IDD_NOTEOPTS     260
#define IDD_PREFS        270
#define IDD_TEXT         280

/* dialog controls */
#define IDC_PROMPT_LABEL 201
#define IDC_PROMPT_EDIT  202
#define IDC_PS_PAPER     211
#define IDC_PS_ORIENT    212
#define IDC_PS_WIDTH     213
#define IDC_PS_HEIGHT    214
#define IDC_PS_TOP       215
#define IDC_PS_BOTTOM    216
#define IDC_PS_LEFT      217
#define IDC_PS_RIGHT     218
#define IDC_PS_NUMBERS   219
#define IDC_PS_PRESET    209
#define IDC_CH_TYPE      221
#define IDC_CH_TITLE     222
#define IDC_CH_DATA      223
#define IDC_CH_SUMMARY   224
#define IDC_NOTE_LABEL   231
#define IDC_NOTE_TEXT    232
#define IDC_LIST_LABEL   241
#define IDC_LIST_KIND    242
#define IDC_LIST_ITEMS   243
#define IDC_LIST_EDIT    244
#define IDC_LIST_DELETE  245
#define IDC_LIST_KINDLBL 246
#define IDC_FIND_WHAT    251
#define IDC_FIND_REPL    252
#define IDC_FIND_CASE    253
#define IDC_FIND_WORD    254
#define IDC_FIND_PREV    255
#define IDC_FIND_REPLACE 256
#define IDC_FIND_ALL     257
#define IDC_NO_FORMAT    261
#define IDC_NO_RESTART   262
#define IDC_PREF_ARROW   271
#define IDC_PREF_ANNOUNCE 272
#define IDC_PREF_RESUME  273
#define IDC_PREF_FONT    274
#define IDC_PREF_SIZE    275
#define IDC_PREF_OWN     279
#define IDC_PREF_FORMAT  278
#define IDC_TEXT_BODY    281
#define IDD_SORT         290
#define IDC_SORT_WHAT    291
#define IDC_SORT_ORDER   292
#define IDD_SELALL       295
#define IDC_SELALL_PAGE  296
#define IDC_SELALL_ALL   297
#define IDD_MERGE        310
#define IDC_MERGE_CELL   311
#define IDC_MERGE_ACROSS 312
#define IDC_MERGE_DOWN   313

/* main window children */
#define IDC_EDIT         300
#define IDC_STATUS       301
#define IDC_HIDDEN       302

/* File */
#define IDM_FILE_NEW       40001
#define IDM_FILE_OPEN      40002
#define IDM_FILE_SAVE      40003
#define IDM_FILE_SAVEAS    40004
#define IDM_FILE_PAGESETUP 40005
#define IDM_FILE_PRINT     40007
#define IDM_FILE_EXIT      40006
#define IDM_FILE_RECENT    40050   /* 40050..40058 */

/* Edit */
#define IDM_EDIT_UNDO      40101
#define IDM_EDIT_REDO      40102
#define IDM_EDIT_CUT       40103
#define IDM_EDIT_COPY      40104
#define IDM_EDIT_PASTE     40105
#define IDM_EDIT_PASTEPLAIN 40106
#define IDM_EDIT_SELALL    40107
#define IDM_EDIT_FIND      40108
#define IDM_EDIT_FINDNEXT  40109
#define IDM_EDIT_FINDPREV  40110
#define IDM_EDIT_REPLACE   40111
#define IDM_EDIT_GOTOLINE  40112

/* View */
#define IDM_VIEW_STATUS    40201
#define IDM_VIEW_ZOOMIN    40202
#define IDM_VIEW_ZOOMOUT   40203
#define IDM_VIEW_ZOOMRESET 40204

/* Insert */
#define IDM_INS_FOOTNOTE   40301
#define IDM_INS_ENDNOTE    40302
#define IDM_INS_CHART      40303
#define IDM_INS_TABLE      40304
#define IDM_INS_LINK       40305
#define IDM_INS_PAGEBREAK  40306
#define IDM_INS_DATETIME   40307
#define IDM_INS_TOC        40308
#define IDM_INS_PICTURE    40309
#define IDM_INS_COMMENT    40310
#define IDM_INS_EDGES      40311

/* Format */
#define IDM_FMT_FONT       40401
#define IDM_FMT_BOLD       40402
#define IDM_FMT_ITALIC     40403
#define IDM_FMT_UNDERLINE  40404
#define IDM_FMT_STRIKE     40405
#define IDM_FMT_SUPER      40406
#define IDM_FMT_SUB        40407
#define IDM_FMT_NORMAL     40410
#define IDM_FMT_H1         40411   /* 40411..40416 */
#define IDM_FMT_H6         40416
#define IDM_FMT_ALIGN_L    40420
#define IDM_FMT_ALIGN_C    40421
#define IDM_FMT_ALIGN_R    40422
#define IDM_FMT_ALIGN_J    40423
#define IDM_FMT_BULLETS    40424
#define IDM_FMT_NUMBERING  40425
#define IDM_FMT_INDENT     40426
#define IDM_FMT_OUTDENT    40427
#define IDM_FMT_LS_1       40430
#define IDM_FMT_LS_115     40431
#define IDM_FMT_LS_15      40432
#define IDM_FMT_LS_2       40433
#define IDM_FMT_LARGER     40440
#define IDM_FMT_SMALLER    40441
#define IDM_FMT_PLUS1      40442
#define IDM_FMT_MINUS1     40443
#define IDM_FMT_MERGE      40450
#define IDM_FMT_SPLIT      40451
#define IDM_TAB_ROWABOVE   40452
#define IDM_TAB_ROWBELOW   40453
#define IDM_TAB_COLLEFT    40454
#define IDM_TAB_COLRIGHT   40455
#define IDM_TAB_DELROW     40456
#define IDM_TAB_DELCOL     40457
#define IDM_TAB_DELETE     40458

/* References */
#define IDM_REF_READ       40501
#define IDM_REF_EDIT       40502
#define IDM_REF_LIST       40503
#define IDM_REF_OPTIONS    40504
#define IDM_REF_TOENDNOTES 40505
#define IDM_REF_TOFOOTNOTES 40506
#define IDM_REF_CHARTDATA  40507
#define IDM_REF_DELETE     40508
#define IDM_REF_OPENLINK   40509
#define IDM_REF_COPYLINK   40510

/* Navigate */
#define IDM_NAV_NEXTPAGE   40601
#define IDM_NAV_PREVPAGE   40602
#define IDM_NAV_FIRSTPAGE  40603
#define IDM_NAV_LASTPAGE   40604
#define IDM_NAV_GOTOPAGE   40605
#define IDM_NAV_NEXTHEAD   40610
#define IDM_NAV_PREVHEAD   40611
#define IDM_NAV_HEAD1      40612
#define IDM_NAV_HEAD2      40613
#define IDM_NAV_HEAD3      40614
#define IDM_NAV_NEXTTABLE  40620
#define IDM_NAV_PREVTABLE  40621
#define IDM_NAV_CELLRIGHT  40622
#define IDM_NAV_CELLLEFT   40623
#define IDM_NAV_CELLDOWN   40624
#define IDM_NAV_CELLUP     40625
#define IDM_NAV_NEXTNOTE   40630
#define IDM_NAV_PREVNOTE   40631
#define IDM_NAV_NEXTCHART  40632
#define IDM_NAV_PREVCHART  40633
#define IDM_NAV_NEXTPIC    40634
#define IDM_NAV_PREVPIC    40635
#define IDM_NAV_NEXTCOMMENT 40636
#define IDM_NAV_PREVCOMMENT 40637
#define IDM_NAV_ELEMENTS   40640
#define IDM_NAV_WHERE      40641
#define IDM_NAV_NEXTKIND   40642
#define IDM_NAV_PREVKIND   40643

/* Tools / Help */
#define IDM_TOOLS_WORDCOUNT 40701
#define IDM_TOOLS_REPAGINATE 40702
#define IDM_TOOLS_PREFS     40703
#define IDM_TOOLS_SORT      40704
#define IDM_TOOLS_CHANGES   40705
#define IDM_TOOLS_LETTERS   40706
#define IDM_TOOLS_CHECKDOC  40707
#define IDM_HELP_KEYS       40801
#define IDM_HELP_ABOUT      40802
#define IDM_HELP_CHECK      40803
#define IDM_HELP_GUIDE      40804

#endif
