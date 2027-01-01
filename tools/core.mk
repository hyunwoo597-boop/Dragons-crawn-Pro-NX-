include Makefile
.PHONY: nx
nx: $(OBJECTS)
	rm -f $(OUT) && $(AR) rcs $(OUT) $(OBJECTS)
