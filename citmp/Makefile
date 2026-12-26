S=$(CURDIR)/../src
O=$(CURDIR)/obj
CXX=x86_64-w64-mingw32-g++-posix
OBJS=$(patsubst $(S)/%.cpp,$(O)/%.o,$(wildcard $(S)/*.cpp))
AccessWord.exe: $(OBJS) $(O)/app_res.o
	$(CXX) -municode -mwindows -static -o $@ $^ -lcomctl32 -lcomdlg32 -lshell32 -lgdi32 -luser32 -lkernel32 -lole32 -loleaut32 -loleacc -luuid -lgdiplus -lwinspool -lversion $(XL)
$(O)/%.o: $(S)/%.cpp $(wildcard $(S)/*.h)
	$(CXX) -std=c++17 -O2 -Wall -municode -DUNICODE -D_UNICODE -c $< -o $@
$(O)/app_res.o: $(wildcard $(S)/*.rc) $(wildcard $(S)/*res*.h) $(S)/app.manifest
	cd $(S)/.. && x86_64-w64-mingw32-windres -i src/app.rc -o $@
