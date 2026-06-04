CC      = C:/Users/7390/Downloads/mingw64/mingw64/bin/gcc
WINDRES = C:/Users/7390/Downloads/mingw64/mingw64/bin/windres
CFLAGS  = -Os -s -Wall -Wextra
LIBS    = -luser32 -lkernel32 -lole32 -lshell32 -lcomctl32
TARGET  = health_assistant.exe
RES_OBJ = health_assistant_res.o

all: $(TARGET)

$(TARGET): health_assistant.c $(RES_OBJ)
	$(CC) $(CFLAGS) -o $(TARGET) health_assistant.c $(RES_OBJ) $(LIBS)

$(RES_OBJ): health_assistant.rc
	$(WINDRES) health_assistant.rc -O coff -o $(RES_OBJ)

clean:
	del /Q $(TARGET) $(RES_OBJ) health_assistant.ini health_assistant.log 2>nul || rm -f $(TARGET) $(RES_OBJ) health_assistant.ini health_assistant.log

run: $(TARGET)
	$(TARGET)
