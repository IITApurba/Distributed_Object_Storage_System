BUILD_DIR ?= build
JOBS ?= 8

.PHONY: all configure build test cluster docker compose-up compose-down format clean

all: build

configure:
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release

build: configure
	cmake --build $(BUILD_DIR) -j$(JOBS)

test: build
	ctest --test-dir $(BUILD_DIR) --output-on-failure

cluster: build
	./scripts/local_cluster.sh

docker:
	docker build -t distributed-object-storage:latest -f deploy/docker/Dockerfile .

compose-up:
	docker compose -f deploy/docker/docker-compose.yml up --build -d

compose-down:
	docker compose -f deploy/docker/docker-compose.yml down

format:
	find include src tests tools -name '*.h' -o -name '*.cpp' | xargs clang-format -i

clean:
	rm -rf $(BUILD_DIR)
