# Help

F1 or **Help → CALD3 Handbook** opens a Kirigami page containing the original help
topics and Linux-specific guidance. The native contents list replaces the
original RoboHelp frames and scripted contents/search interface.

- The original `whxdata/whtdata0.xml` supplies 63 topics in 16 books, in
  source order.
- A **CALD3 on Linux** book adds six topics: CALD3 on Linux, Keyboard
  shortcuts, Looking up words from other applications, Pronunciation
  practice, Colour key, and Solving problems.
- **Find a help topic** matches every word typed against the topic's title
  and body, ignoring case. Matching topics retain their parent books.
  Topic text is prepared on the background pool; filtering reads no corpus
  files on the interface thread. Clear the field to restore all topics.
- Topic links stay within help. Back and Forward follow its reading
  history. The requested topic follows link navigation, so selecting an
  earlier topic in the contents always opens it again.
- An explicit click on an HTTP or HTTPS link opens the desktop browser.
  Embedded network requests and redirects remain blocked. Missing topics
  produce an inline error.

The contents and topic view sit side by side in a wide window and stack
vertically in a narrow window. The topic list supports keyboard selection
and Enter. Named Back and Forward actions sit in the page toolbar.

The browser and its off-the-record profile are created on first opening
and destroyed when the page is hidden. Original help scripts are disabled;
images and styles come from the local help collection. Native topics are
application resources and contain the C++ application's commands and XDG
storage locations.

Application Help routes select topics for the dictionary, SMART, advanced
search, pictures, study pages, exercises, lists, notes and preferences.
The handbook includes legal, editorial and software acknowledgements. The
Help menu also provides the colour key and About CALD3.
`HelpBrowser::topic()` holds the route mapping.

`help.skn` also contains `CALD help centre 170108.zip`, a January 2008 archive
of the same help resources. The application serves the extracted collection;
the reader also supports the nested archive.

`tests/qml/tst_helppage.cpp` opens all 69 topics, verifies their local links
and images, searches body text with multiple words, follows real anchors,
checks external-browser dispatch, and exercises Back/Forward. It also
checks lazy browser creation, off-the-record storage, and rejection of
file/data/HTTP/HTTPS/WS/WSS content transports.
