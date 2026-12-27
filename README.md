# Distributed Object Storage System

A distributed object store written in C++20, using gRPC for networking and RocksDB for local
storage. Objects are placed with consistent hashing, replicated with tunable quorums, protected by
checksums and a write-ahead log, and repaired in the background after failures.

## Architecture

Every node runs the same binary: it stores replicas and can coordinate any client request. There
is no leader and no separate metadata service.

### Cluster view

A client talks to any node, which becomes the coordinator for that request. The coordinator looks
up the key's `N` replicas on the hash ring; it may or may not be one of them. Nodes talk to each
other through a separate gRPC `Replica` service.

```mermaid
flowchart TB
    client["Client<br/>dosctl / C++ library"]

    subgraph cluster["Cluster of identical nodes (five shown, N = 3)"]
        n1["Node 1<br/>coordinator"]
        n2["Node 2<br/>replica"]
        n3["Node 3<br/>replica"]
        n4["Node 4<br/>replica"]
        n5["Node 5<br/>not a replica<br/>for this key"]
    end

    client -- "ObjectStore service (gRPC)" --> n1
    n1 --> n2
    n1 --> n3
    n1 --> n4
    n1 ~~~ n5
```

### Inside a node

```mermaid
flowchart TB
    client["Client"]
    peers["Other nodes"]

    subgraph node["dos-node"]
        direction TB

        subgraph api["gRPC server"]
            object["ObjectService<br/>client API"]
            replica["ReplicaService<br/>node-to-node API"]
        end

        subgraph logic["Request coordination and repair"]
            coordinator["Coordinator<br/>quorum reads and writes"]
            readrepair["RepairQueue<br/>read repair"]
            handoff["HintedHandoff"]
            antientropy["AntiEntropy"]
        end

        subgraph state["Cluster state"]
            ring["HashRing<br/>placement"]
            membership["Membership<br/>alive / suspect / dead"]
        end

        routed["RoutedTransport<br/>local or remote?"]
        remote["GrpcTransport"]

        subgraph storage["StorageEngine"]
            wal["Write-ahead log"]
            rocks[("RocksDB<br/>metadata, data, hints")]
            wal -- "then apply" --> rocks
        end
    end

    client --> object
    peers -- "incoming replica calls" --> replica

    object --> coordinator
    coordinator --> readrepair
    coordinator --> routed
    readrepair --> routed
    handoff --> routed
    antientropy --> routed
    coordinator -. "placement and liveness" .-> state

    routed -- "this node" --> storage
    routed -- "another node" --> remote
    remote -- "outgoing replica calls" --> peers

    replica --> storage
    coordinator -- "save hint" --> storage
```

For readability the diagram leaves out some lookups: hinted handoff and anti-entropy also read the
storage engine and membership, anti-entropy and `ReplicaService` consult the ring, and membership
is kept current by heartbeats between nodes.

### Write path

```mermaid
sequenceDiagram
    participant C as Client
    participant O as Coordinator
    participant A as Replica A
    participant B as Replica B
    participant D as Replica C (down)

    C->>O: Put(key, data)
    O->>O: Stamp version and CRC32C, pick replicas on the ring
    par to all replicas at once
        O->>A: Store
        O->>B: Store
        O->>D: Store
    end
    A-->>O: ack (logged, then applied)
    B-->>O: ack (logged, then applied)
    O-->>C: success once W = 2 have acknowledged
    D--xO: no answer
    O->>O: Save a hint for Replica C
    Note over O,D: Hinted handoff delivers the write when Replica C returns
```

A replica already known to be dead is not contacted: the coordinator saves the hint straight away.

### Read path

```mermaid
sequenceDiagram
    participant C as Client
    participant O as Coordinator
    participant A as Replica A
    participant B as Replica B
    participant D as Replica C (stale)

    C->>O: Get(key)
    par metadata only
        O->>A: Head
        O->>B: Head
        O->>D: Head
    end
    A-->>O: version 2
    B-->>O: version 2
    Note over O: R = 2 answers, newest is version 2
    O->>A: Fetch payload from one replica
    A-->>O: object, checksum verified
    O-->>C: object
    D-->>O: version 1 (late reply)
    O->>D: Read repair pushes version 2 in the background
```

## Repository layout

| Path | Contents |
|------|----------|
| `proto/` | gRPC service and message definitions |
| `include/dos/`, `src/common/` | status type, CRC32C, hashing, hybrid clock, thread pool, config |
| `src/ring/` | consistent hash ring |
| `src/storage/` | object records, write-ahead log, RocksDB engine |
| `src/cluster/` | membership and failure detection |
| `src/replication/` | coordinator, hinted handoff, read repair, anti-entropy |
| `src/net/` | gRPC replica transport and type conversion |
| `src/server/` | gRPC services, node lifecycle, `dos-node` entry point |
| `src/client/`, `tools/` | client library and `dosctl` command line tool |
| `tests/` | unit tests and multi-node integration tests |
| `deploy/` | Dockerfile, Docker Compose cluster, Kubernetes manifests |

## Implementation

### Data placement

`HashRing` maps each node to many virtual tokens (128 by default) on a 64-bit ring. A key is
stored on the first `N` distinct nodes clockwise from its hash. Virtual nodes spread load evenly,
and adding or removing a node only moves the keys next to its tokens. The hash is defined in the
code (FNV-1a followed by a splitmix64 finalizer) so that every node computes the same placement.

### Replication and consistency

`N`, `W` and `R` are set per cluster, and each request may override the required acknowledgements
with `one`, `quorum` or `all`. With the defaults (`N=3, W=2, R=2`) the read and write sets
overlap and one replica can be down.

- **Write:** the coordinator stamps the object with a version, sends it to all `N` replicas at
  once and replies as soon as `W` of them acknowledge. The remaining writes finish in the
  background.
- **Read:** the coordinator asks all replicas for metadata only, waits for `R` answers, picks the
  newest version and then downloads the payload from a single replica, preferring its own copy.
- **Delete:** a delete is a write of a tombstone, so it replicates and repairs like any other
  write. Tombstones are purged after a grace period of 24 hours.

Versions come from a hybrid logical clock (wall-clock milliseconds plus a counter). Conflicting
writes are resolved by last writer wins.

### Storage engine and write-ahead logging

Each change is appended to a write-ahead log and only then applied to RocksDB.

- Every log entry is framed with its length and CRC32C. On restart the log is replayed, and a torn
  tail left by a crash is cut off.
- **Group commit:** concurrent writers share one `fsync`. The first becomes the leader and flushes
  everything queued while the others wait.
- RocksDB's own log is disabled so that data is journaled once. A checkpoint flushes all column
  families atomically and then empties the log.
- Metadata, object data and hints live in separate column families. Large values are kept in blob
  files so that compaction does not rewrite them repeatedly.

### Integrity validation

The CRC32C of an object is computed when it is written and checked when a replica receives it,
when it is read from disk, when it is fetched from a peer and finally by the client after
download. A replica whose copy fails the check is skipped, the read is served from another
replica, and the damaged copy is rewritten in the background.

### Failure handling and repair

Nodes ping each other. A silent peer becomes *suspect* and then *dead*; dead peers are skipped so
requests do not wait on timeouts. Three mechanisms bring replicas back in line, all off the
request path:

| Mechanism | When it acts |
|-----------|--------------|
| **Hinted handoff** | A replica misses a write. The coordinator logs a hint and delivers it when the replica returns. |
| **Read repair** | A read finds a replica that is stale, missing the object or corrupt. It is queued for repair. |
| **Anti-entropy** | Periodically, peers compare digests of 256 hash buckets and push only the objects that differ. |

Hints do not count towards `W`: an acknowledged write is on at least `W` real replicas. A write
that fails to reach `W` returns an error but is not rolled back on the replicas that accepted it.

### Concurrency and I/O

- Writes to one key are serialized by a striped lock (256 stripes); different keys proceed in
  parallel.
- Reads take no key locks. Metadata and data are read from one RocksDB snapshot, so a concurrent
  overwrite can never produce a mixed result.
- Replica writes and metadata reads use gRPC's asynchronous callback API, and local disk work runs
  on an I/O thread pool, so all replicas are contacted in parallel.
- Objects are streamed in 256 KiB chunks. The payload is held in one shared immutable buffer
  across the fan-out rather than copied per replica.
- CRC32C uses the CPU's CRC instructions (ARMv8 or SSE4.2), with a table-based fallback.
- A limit on in-flight requests rejects excess load instead of queueing it without bound.

## Building

Requirements: a C++20 compiler, CMake 3.20+, gRPC, Protocol Buffers, RocksDB and GoogleTest.

```bash
# macOS
brew install cmake grpc protobuf rocksdb googletest pkgconf

# Debian / Ubuntu
sudo apt install build-essential cmake pkg-config libgrpc++-dev protobuf-compiler \
    protobuf-compiler-grpc libprotobuf-dev librocksdb-dev libgtest-dev

make build
make test
```

## Running

### Local processes

```bash
make cluster                      # five nodes on ports 7001-7005

build/tools/dosctl put photos/cat.jpg ./cat.jpg
build/tools/dosctl get photos/cat.jpg ./copy.jpg
build/tools/dosctl head photos/cat.jpg
build/tools/dosctl --consistency=all get photos/cat.jpg ./copy.jpg
build/tools/dosctl delete photos/cat.jpg
build/tools/dosctl status         # membership and pending hints
```

`dosctl --servers=host:port,host:port` fails over to the next address when a node is unreachable.

### Docker Compose

```bash
make compose-up
build/tools/dosctl --servers=localhost:7001,localhost:7002 status
make compose-down
```

### Kubernetes

The manifests deploy a five-node StatefulSet with a persistent volume per node, a headless service
for node-to-node DNS, a client service and a disruption budget.

```bash
make docker                       # then push or load the image into your cluster
kubectl apply -f deploy/k8s/namespace.yaml
kubectl apply -f deploy/k8s/
kubectl -n object-storage port-forward svc/dos 7001:7000
```

## Configuration

Each flag can also be set through an environment variable, for example `--write-quorum` as
`DOS_WRITE_QUORUM`.

| Flag | Default | Meaning |
|------|---------|---------|
| `--node-id` | required | unique name of this node |
| `--peers` | required | `id=host:port` for every node, including this one |
| `--listen` | `0.0.0.0:7000` | gRPC listen address |
| `--data-dir` | `data` | location of the log and RocksDB files |
| `--replicas` | `3` | N, copies of each object |
| `--write-quorum` | `2` | W |
| `--read-quorum` | `2` | R |
| `--virtual-nodes` | `128` | ring tokens per node |
| `--io-threads` | `16` | local disk I/O threads |
| `--max-inflight` | `1024` | concurrent client requests before rejecting |
| `--rpc-timeout-ms` | `2000` | deadline for replica calls |
| `--sync-wal` | `1` | `0` skips `fsync` on the log |
| `--hint-interval-ms` | `2000` | how often hints are delivered |
| `--anti-entropy-ms` | `30000` | how often replicas are compared |

## Scope

- Membership is static: adding or removing nodes means updating `--peers` and restarting.
- Objects are limited to 64 MiB and buffered in memory while a request is served.
- Traffic is unencrypted and unauthenticated, so run it on a trusted network.
