# SCRIN 1.0 filesystem specification

**OPUS · Fundamentum · F6a · 17 December 2026**

SCRIN stores named byte sequences in a directory tree. Its central design
rule is that saving a document must preserve the last committed copy until
the replacement is complete. Two independently locatable metadata generations
let a reader find a consistent directory after an interrupted update.

This document defines the disk format and required behavior. The examples
are reference values for implementers. Implementation and fault testing
follow in F6b–F6d.

| To… | Read |
| --- | --- |
| Locate both headers and decode a volume | [Layout](#2-volume-layout) and [header](#3-volume-header) |
| Walk a directory and read a file | [Records](#5-directory-records), [names](#6-names-and-paths) and [extents](#8-file-contents-and-allocation) |
| Decide whether a volume is safe to use | [Integrity](#9-checksums) and [mounting](#10-mounting-and-recovery) |
| Change or recover a document | [Transactions](#11-safe-saves) and [failures](#12-failure-handling) |
| Check an independent implementation | [Reference images](#14-reference-images) and [acceptance cases](#15-acceptance-cases) |

## 1. Scope and conventions

- A **volume** is a bounded range supplied by the storage layer. Its base
  and size must be known independently of the filesystem. The initial
  volume is a whole disposable raw image. A future GPT partition can
  supply the same interface.
- A **sector** is 512 bytes. A **block** is 4,096 bytes or eight sectors.
  Block numbers are zero-based and relative to the volume. Block `b`
  starts at disk LBA `volume_start + 8 × b`. Check every conversion and
  range before I/O, including the end of the last sector.
- Byte offsets in tables are hexadecimal and relative to the named
  structure. Sizes are decimal bytes. Integers are unsigned little-endian
  unless explicitly signed. UUIDs and strings are byte sequences. Encode
  fields by offset, independently of compiler padding or host byte order.
- Reserved bytes and unknown flag bits must be zero. Readers must reject
  unsupported layouts before writing. Never infer permission to write
  from a label, drive letter, signature or UUID.
- SCRIN assumes one writer and serialized updates. A flush must make all
  earlier writes durable before the next phase proceeds. A device that
  cannot provide this ordering cannot support writable SCRIN mounts.

## 2. Volume layout

Obtain the volume length from the storage layer. Reject a partial block
or a volume smaller than seven blocks (two minimal generations and one
data block). Locate both header blocks **before** interpreting either header.

| Symbol | Definition |
| --- | --- |
| `N` | Volume length in bytes divided by 4,096 |
| `R` | Record capacity including root, chosen at format time, at least 1 |
| `M` | Bitmap blocks per generation, `ceil(N / 32768)` |
| `D` | Directory blocks per generation, `ceil(R / 16)` |
| `G` | Blocks per generation, `1 + M + D` |

Use checked arithmetic, computing ceilings by quotient and remainder.
Require `N > 2 × G`. Reject values the implementation cannot safely
address or validate. All ranges below include both endpoints.

| Region | First block | Last block | 64 MiB, 256 records |
| --- | ---: | ---: | ---: |
| Header A | 0 | 0 | 0 |
| Bitmap A | 1 | M | 1 |
| Directory A | 1 + M | G − 1 | 2–17 |
| File data | G | N − G − 1 | 18–16,365 |
| Directory B | N − G | N − M − 2 | 16,366–16,381 |
| Bitmap B | N − M − 1 | N − 2 | 16,382 |
| Header B | N − 1 | N − 1 | 16,383 |

Both tables and bitmaps run in increasing address order. Only their
placement is mirrored. The second header begins at the **first byte of
the last block**, eight sectors before the end of the volume. A damaged
first header cannot hide the second.

The initial profile has 131,072 sectors, 16,384 blocks, 36 metadata blocks
(144 KiB) and 16,348 data blocks (66,961,408 bytes). Each generation holds
one 64 KiB directory. Read it a block at a time. An implementation may
support just this profile initially and return an explicit unsupported
geometry error for other valid capacities.

## 3. Volume header

The header occupies the first 512 bytes of its block. Zero the remaining
3,584 bytes. They are reserved and outside the header CRC.

| Offset | Bytes | Field | SCRIN 1.0 rule |
| --- | ---: | --- | --- |
| `0x000` | 8 | Signature | `53 43 52 49 4E 46 53 00` (ASCII `SCRINFS` and one NUL) |
| `0x008` | 2 | Major version | 1 |
| `0x00A` | 2 | Minor version | 0 |
| `0x00C` | 2 | Header size | 512 |
| `0x00E` | 1 | Slot | 0 at block 0, 1 at block N − 1 |
| `0x00F` | 1 | Reserved | Zero |
| `0x010` | 16 | Volume UUID | Canonical byte order |
| `0x020` | 32 | Volume label | Up to 31 ASCII bytes, NUL terminated, remainder zero |
| `0x040` | 8 | Generation | Nonzero, strictly increasing |
| `0x048` | 8 | Volume blocks | Must equal independently measured N |
| `0x050` | 4 | Sector bytes | 512 |
| `0x054` | 4 | Block bytes | 4,096 |
| `0x058` | 4 | Record capacity | R, including root |
| `0x05C` | 4 | Required features | Zero |
| `0x060` | 8 | First bitmap block | Must match section 2 for this slot |
| `0x068` | 8 | First directory block | Must match section 2 for this slot |
| `0x070` | 4 | Bitmap CRC | Entire M-block region |
| `0x074` | 4 | Directory CRC | Entire D-block region |
| `0x078` | 4 | Header CRC | See section 9 |
| `0x07C` | 388 | Reserved | Zero through `0x1FF` |

Generate a fresh nonzero UUID for each newly formatted volume. Store the
16 bytes in the order obtained by removing hyphens from the canonical
hexadecimal spelling and decoding each successive pair. Both slots share
one UUID. Preserve label capitalization. Drive letters are assigned at
mount time and do not appear in any on-disk path.

The format version is independent of the OPUS release. A 1.0 implementation
accepts exactly 1.0 with no required feature bits. A future minor release
needs an explicit compatibility rule before an older reader can accept it.

## 4. Allocation bitmap

Each generation describes its own file data and reserves **both** metadata
regions. One bit represents one block. Bit 0 is the least significant bit.

    byte index = block number divided by 8, rounded down
    mask       = 1 shifted left by (block number modulo 8)

Set a bit to 1 for a reserved or allocated block and 0 for a free data
block. Set every padding bit after block N − 1 to 1, including all
remaining bytes of the allocated bitmap region. For the 64 MiB profile,
bytes 2,048 through 4,095 of each bitmap are therefore all `FF`.

Within a generation, reconstruct expected ownership from the metadata
ranges and live file extents. Reject double ownership, missing allocations
and unexplained set bits. Across generations, unchanged files may share
blocks. The writer protects the bitwise OR of both validated bitmaps.
Compute this union as needed in memory.

## 5. Directory records

Each generation has one central directory table. Slot `i` is record ID
`i`, at byte `256 × i` within that table, with `0 ≤ i < R`. Zero any
padding after the last slot. Tables use the same IDs for unchanged records.
Slot 0 is the root. The initial profile leaves 255 slots shared between
ordinary files and subdirectories.

| Offset | Bytes | Field | Rule |
| --- | ---: | --- | --- |
| `0x00` | 1 | Type | 0 unused, 1 ordinary file, 2 directory |
| `0x01` | 1 | Attributes | Bit 0 read-only, other bits zero |
| `0x02` | 1 | Name length | Byte count, excluding padding |
| `0x03` | 1 | Extent count | 0 through 8 |
| `0x04` | 4 | Parent ID | Must refer to a live directory |
| `0x08` | 8 | File length | Exact number of content bytes |
| `0x10` | 8 | Creation time | Signed, see section 7 |
| `0x18` | 8 | Modification time | Signed, see section 7 |
| `0x20` | 64 | Name | Case preserved, unused bytes zero |
| `0x60` | 96 | Extents | Eight 12-byte descriptors in file order |
| `0xC0` | 4 | Content CRC | Zero for directories and empty files |
| `0xC4` | 4 | Record CRC | Includes the stored content CRC |
| `0xC8` | 56 | Reserved | Zero through `0xFF` |

- An unused slot is entirely zero, including its CRC fields. Unknown
  types and attribute bits are unsupported.
- Root is a directory with parent 0, name length 0 and an empty name
  field. Display it as `\`. Only root may be its own parent.
- Directories have no payload. File length, extent count, descriptors
  and content CRC are zero. Find children by matching their parent IDs.
- A read-only file cannot be changed, renamed or deleted by an ordinary
  operation. A read-only directory also forbids changes to its child list.
  A read-only mount overrides all record permissions.

## 6. Names and paths

Except for root, use 1–63 ASCII bytes per component. Permit letters,
digits, interior spaces, period, hyphen, underscore, apostrophe, parentheses
and comma. Reject leading or trailing spaces, a final period, standalone
`.` or `..` and all other bytes. Extensions are optional parts of the name.
Never silently truncate a name or path.

Compare names by mapping ASCII `a`–`z` to `A`–`Z` only. Preserve the
stored spelling. No two live children of the same parent may compare
equal, even if one is a directory and the other a file.

Root has depth zero. Allow eight directory levels below it. A final
ordinary filename consumes no directory level. The complete path, such
as `C:\Letters\December.txt`, may contain at most 255 characters including
the three-character drive and root prefix and every separator. Count the
prefix even before a letter is assigned. Exclude any in-memory terminator.
Check all descendants when moving or renaming a directory.

Walk each parent chain to root. Reject missing or non-directory parents,
cycles, excessive depth and excessive path length. Lookup starts at root
and resolves one component at a time. The shell's input capacity is a
separate implementation limit.

## 7. Time

The SCRIN epoch is **1 January 0001 at 00:00:00 UTC**. Store elapsed
whole seconds as signed 64-bit two's-complement little-endian integers.
Use the proleptic Gregorian calendar with 86,400 seconds per day and no
separate leap-second encoding. Store UTC and convert to local civil time
only for display.

Zero means **unknown**. Consequently the epoch instant itself cannot be
represented as a known time. The first second after the epoch is 1.
Use checked arithmetic for conversions. Report an unsupported display
range without altering a stored timestamp.

| UTC instant | Stored seconds |
| --- | ---: |
| Unknown or exact epoch | 0 |
| 0001-01-01 00:00:01 | 1 |
| 1970-01-01 00:00:00 | 62,135,596,800 |
| 2000-01-01 00:00:00 | 63,082,281,600 |
| 2026-12-17 00:00:00 | 63,933,062,400 |

Set creation time on creation and preserve it on replacement. Publish
modification time with the new contents. Use zero for an event whose time
is unavailable. Reading a file changes no timestamps. Only generation
numbers determine which metadata is current.

## 8. File contents and allocation

Descriptor `j` begins at `0x60 + 12 × j`. It contains an eight-byte
starting block followed by a four-byte block count. Each used descriptor
has a positive count. The first `extent_count` descriptors are used.
Zero all remaining descriptors. Concatenate runs in descriptor order,
regardless of their physical order.

For each run require `G ≤ start < N − G` and `count ≤ N − G − start`.
Validate the start before subtracting. The sum of the counts must equal
`ceil(file_length / 4096)`. An empty file has no extents. Do not expose
padding through reads. Zero the unused tail of the final block when
creating or replacing a file. File contents are arbitrary bytes. Text
encoding and line endings belong to the application.

### Choosing free space

1. Scan the union of both bitmaps in ascending data-block order. A run
   consists of consecutive zero bits. Prefer the first single run large
   enough. Allocate only the required prefix.
2. While searching, retain at most the eight largest runs, breaking ties
   by lower start block. If no single run fits, consume these in descending
   size order, taking only the needed portion of the final run. Never use
   more than eight descriptors. Respect the 32-bit count limit when
   dividing very long runs into representable extents.
3. If this fails, simulate the same search against the current bitmap
   alone. If that would succeed, a single metadata checkpoint may release
   enough space. Publish an unchanged copy of the current state in the
   older slot using section 11, then recompute the union and retry once.
   Never allocate from the hypothetical result before a verified checkpoint.
4. Otherwise report insufficient free space or excessive fragmentation.
   A full directory is a separate error. Do not write a partial replacement
   or overwrite existing contents to make room.

The file length field can describe more data than eight extents or a
particular volume can hold. Enforce all three limits. Applications may
impose smaller limits on editable documents.

## 9. Checksums

Use CRC-32/ISO-HDLC throughout. Start with the bit-by-bit implementation.
Store the final 32-bit result little-endian. For streaming reads, carry
the running state across chunks and apply the final XOR once.

~~~text
crc = 0xFFFFFFFF
for each byte in increasing logical order
    crc = crc XOR byte
    repeat 8 times
        low = crc AND 1
        crc = crc shifted right one bit, filling with zero
        if low is 1
            crc = crc XOR 0xEDB88320
return crc XOR 0xFFFFFFFF
~~~

The empty input yields `00000000`. ASCII `123456789` without a terminator
yields `CBF43926`. CRCs detect accidental damage. They cannot authenticate
a volume or reconstruct lost bytes.

| Object | Bytes covered |
| --- | --- |
| Ordinary file | Exactly its logical length, in extent order, excluding padding |
| Live record | All 256 bytes with only bytes `0xC4–0xC7` treated as zero |
| Directory | All D blocks including stored record CRCs, unused slots and padding |
| Bitmap | All M blocks including set padding bits |
| Header | All 512 bytes with only bytes `0x078–0x07B` treated as zero |

Calculate content CRCs before record CRCs. Calculate the directory and
bitmap CRCs before sealing the header. Verify file content on a complete
read. A partial read cannot establish the integrity of the whole file.
SCRIN 1.0 has no individual data-block CRCs.

## 10. Mounting and recovery

Mounting performs **no writes**. A reader must be able to report damage
without modifying the evidence.

1. Obtain the bounded volume and read both fixed header locations. Check
   signatures, header CRCs, slot IDs, version, features, reserved fields
   and geometry. Reject a zero UUID, an unterminated label or a generation
   with the wrong parity for its slot. Do not follow unvalidated offsets.
2. For each supported candidate, derive the expected layout and compare
   the stored positions. Verify its directory and bitmap CRCs. Validate
   every record, name, parent chain, extent and ownership bit. Validate
   each generation separately. A correct CRC never excuses a malformed
   structure.
3. Compare the surviving candidates using the rules below. Record the
   chosen generation and mount mode. Check file data on demand. A full
   offline check also verifies every file's content.

Formatting writes the same initial file tree to A at generation 1 and B
at generation 2. Subsequent commits alternate slots and increment by one.
A holds odd generations and B holds even generations. Zero is invalid.
Refuse any operation that would wrap the counter, including a checkpoint.

| Evidence | Required action |
| --- | --- |
| Two valid, consistent generations | Select the larger counter. Allow writes only on an authorized writable target. |
| One trustworthy generation and an absent, invalidated or damaged peer | Warn and offer only read-only recovery from the surviving generation. |
| No recognizable signature in either position | Report unknown filesystem. |
| Recognizable filesystem but no trustworthy generation | Report damaged volume and refuse mounting. |
| Intact header claiming an unsupported version, feature or geometry | Report unsupported volume. Do not fall back to writing through an older slot. |
| Conflicting intact volume identities, incompatible layouts or contradictory generation history | Refuse mounting and require inspection. |

An intact unsupported header or a conflict between intact headers takes
precedence over recovery from a single generation. An invalidated slot
has a zeroed header sector and makes no claim to the volume.

Consistent pairs agree on UUID, format, required features, volume size,
sector and block sizes, and record capacity. The counters must be consecutive
and match their slots. Slot-specific locations, checksums, content and
labels can differ. Treat a torn header with a failed CRC as damaged. Do
not trust its purported version, UUID or counter. Report device read
errors distinctly from an unrecognized format.

If a complete file read fails its CRC, report the affected file and
withhold it from ordinary use. Preserve it for explicit recovery. Never
silently substitute older contents, automatically repair metadata or
format an unrecognized volume.

## 11. Safe saves

A writer holds exclusive access throughout a transaction. Keep the
current valid generation untouched while preparing its successor.
For example, with A at 3 and B at 2, the next publication replaces B
with generation 4.

1. **Plan.** Validate permissions, paths, record capacity, block ranges
   and generation headroom. Reserve the whole replacement using section 8.
   Keep the operator's unsaved edits available.
2. **Write the data.** Write new blocks, zeroing tail padding. Flush,
   reread and verify the replacement against the intended bytes. Compute
   the content CRC. The current directory still points to the original.
3. **Retire the older slot.** Invalidate its header by zeroing the header
   sector. Flush and confirm invalidation before reusing its metadata.
   Never invalidate the current slot.
4. **Build the successor.** Derive the new table and bitmap from the
   current state and the requested change. Include only this generation's
   live extents plus both reserved regions in its bitmap. Recompute CRCs,
   write the inactive metadata, flush and verify by readback.
5. **Publish last.** Write the successor's complete sealed header with
   the incremented counter. Flush and verify the header and the generation
   it describes. Never assume a 512-byte write is atomic. Report success
   only after confirming publication.
6. **Retain the predecessor.** Recompute protected space from both
   generations. Blocks still named by either remain unavailable.

Creating an empty file, renaming, deleting and checkpointing use the same
publication sequence without unnecessary payload writes. Deletion clears
the entire record in the successor. Do not delete root or a nonempty
directory. A checkpoint republishes the current logical state unchanged
and can release blocks unique to the retired generation. It does not
change file timestamps. Deleted bytes can persist on the device. Neither
secure erasure nor a historical backup is implied.

## 12. Failure handling

| Failure point | Required behavior |
| --- | --- |
| No slot, space or suitable extent plan | Decline the change. Leave the original readable. |
| Replacement write, flush or verification fails before publication | Abort. Preserve the current generation and unsaved edits. |
| Invalidation or inactive metadata update fails | Stop writing. Revalidate before reuse. If only one generation survives, use read-only recovery. |
| Final publication may have reached storage but cannot be confirmed | Report `SAVE STATUS UNCERTAIN`, retain edits and suspend writes until the state is established again. |
| Interruption during publication | Reopen and validate both slots. Select only a complete valid state under section 10. |
| Device fails to respond | Bound the wait, report the I/O failure and return control when safe. Never report success from a timeout. |

An uncertain result is distinct from a confirmed failure. A replacement
may already be current even though the application never saw confirmation.
Do not retry blindly. Recovery depends on the device honoring flushes and
preserving previously durable data. The [F6d QEMU results](../BUILD.md#interrupt-a-scrin-save-in-qemu-f6d)
record the tested boundaries and remount outcomes. Physical power-loss
tolerance remains unverified.

## 13. Offline tools

The host utility is written in C at `tools/scrin.c`. The following
operations describe the planned interface.

| Operation | Responsibility |
| --- | --- |
| `format` | Create a new regular image exclusively, initialize both generations and verify them. Refuse existing destinations and physical devices. |
| `fixture` | Create a separate, reproducible valid or deliberately malformed test image. |
| `info` | Show both headers, UUID, label, geometry, counters and validation results. |
| `list` | Walk a validated directory and display names, types and exact lengths. |
| `check` | Validate both generations and file contents. Identify damaged records and blocks where possible. |
| `extract` | Copy recoverable contents to a separate destination without modifying the source. Report any unverified data explicitly. |

Inspection, checking and extraction open the source read-only. Keep the
original damaged image. Defer repair to an explicit future operation on
a copy. Introduce native OPUS equivalents progressively. ARCA remains a
candidate name for independent backup and restoration.

## 14. Reference images

Use a fresh 64 MiB raw image with 256 records, label `Personal`, zero
timestamps and UUID `00112233-4455-4677-8899-aabbccddeeff` for these
deterministic examples only. The 16 UUID bytes at header offset `0x010` are
`00 11 22 33 44 55 46 77 88 99 AA BB CC DD EE FF`.
Use the layout in section 2 and generations A = 1 and B = 2. Initialize
unused space to zero except for reserved and padding bitmap bits.

**Empty image.** Both tables contain just root. Its first byte is 2.
All other bytes are zero before sealing the record.

**Prepared F6b image.** Create a separate fixture with the same root and
one file in slot 1 of both tables. Its name is `Welcome.txt` (11 bytes),
parent 0, attributes 0, length 14, extent count 1, start block 18, count 1.
Set bit 18 in both bitmaps. Write the following bytes at offset 73,728
(volume-relative LBA 144). This is `Ora et Labora` followed by one LF.

~~~text
4F 72 61 20 65 74 20 4C 61 62 6F 72 61 0A
~~~

Expected CRC-32 values below are hexadecimal integers before little-endian
serialization. Each column describes a freshly constructed image.

| Object | Empty | Prepared F6b |
| --- | --- | --- |
| Root record | `4A81608F` | `4A81608F` |
| File contents | — | `41506C48` |
| Record 1 | Unused | `70B522C5` |
| Each bitmap | `5D78C5EE` | `6B251E13` |
| Each directory | `245CE1BF` | `93B5ACDB` |
| Header A | `6EABD6FB` | `D987001C` |
| Header B | `FB959FFC` | `4CB9491B` |

## 15. Acceptance cases

Use isolated copies. For structural tests, recompute affected CRCs so the
reader reaches the intended validation rule. Compare the source before
and after every read-only test.

| Case | Expected result |
| --- | --- |
| F6b, prepared volume | Select B at 2, read root, list `Welcome.txt` with length 14 and resolve `WELCOME.TXT` to the same record. |
| Header A destroyed | Find B from the external volume boundary. Warn and permit only read-only recovery. |
| B directory CRC damaged | Select A for read-only recovery. Never repair B automatically. |
| Both headers invalid, unsupported version or conflicting UUIDs | Refuse normal mount with the corresponding error before any write. |
| Duplicate names, parent cycle, ninth directory level, overlapping extents or bitmap disagreement | Reject each affected generation even when CRCs match. |
| A file byte changed | Complete read detects the mismatch. A directory listing alone cannot establish file integrity. |
| F6c, empty and multi-block files | Create, read, replace and delete. Remount after each publication and check exact lengths, content and the unaffected file. |
| Eight fragmented runs, then a request needing nine | Accept the representable allocation. Reject the unrepresentable request if a checkpoint cannot resolve it. |
| F6d, full disk and injected write or flush errors | Preserve the last confirmed document and unsaved edits. Distinguish an uncertain final commit. Record each tested interruption point and remount result. |

The initial QEMU diagnostics must use a dedicated SCRIN image. Keep the
boot image, F5 fixtures, boot USB and installed T440p system outside all
filesystem write tests.
