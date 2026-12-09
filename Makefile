IDF_EXPORT := source $(HOME)/esp/esp-idf/export.sh
export INSTANCE EXPECTED_MAC BUILD BACKUP
ESP_SERIE ?= esp-serie

.PHONY: build flash monitor flash-monitor clean menuconfig

build:
	bash -c "$(IDF_EXPORT) 2>/dev/null && idf.py build"

flash:
	@test -n "$$INSTANCE" && test -n "$$EXPECTED_MAC" && test -n "$$BUILD" && test -n "$$BACKUP" || { echo "Define INSTANCE, EXPECTED_MAC, BUILD y BACKUP"; exit 1; }
	bash -c '$(IDF_EXPORT) >/dev/null && python tools/serial_install.py --instance "$$INSTANCE" --expected-mac "$$EXPECTED_MAC" --build "$$BUILD" --backup "$$BACKUP" --esp-serie "$(ESP_SERIE)"'

monitor:
	@test -n "$$INSTANCE" || { echo "Define INSTANCE"; exit 1; }
	"$(ESP_SERIE)" console "$$INSTANCE"

flash-monitor: flash
	"$(ESP_SERIE)" console "$$INSTANCE"

clean:
	bash -c "$(IDF_EXPORT) 2>/dev/null && idf.py fullclean"

menuconfig:
	bash -c "$(IDF_EXPORT) 2>/dev/null && idf.py menuconfig"
