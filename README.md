# Distributed Object Storage System

A distributed object store written in C++20, using gRPC for networking and RocksDB for local
storage. Objects are placed with consistent hashing, replicated with tunable quorums, protected by
checksums and a write-ahead log, and repaired in the background after failures.

## Architecture

Every node is identical: it stores replicas and can coordinate any client request. There is no
leader and no separate metadata service.

```
              client (dosctl / C++ library)
                          |  ObjectStore service
                          v
  +------------------------------------------------+
  | node (coordinator for this request)            |
  |   ObjectService -> Coordinator -> HashRing     |
  |                        |          Membership   |
  |            +-----------+-----------+           |
  |            v                       v           |
  |     local StorageEngine      GrpcTransport     |
  |     (WAL + RocksDB)                |           |
  +------------------------------------|-----------+
                                       |  Replica service
                              +--------+--------+
                              v                 v
                          replica 2         replica 3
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

