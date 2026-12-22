# Native layout coverage in 0.6.1-alpha.1

The provider interface and startup snapshot share the field list in src/runtime/abi-fields.inc. The catalog covers offsets, strides, sizes and virtual slots. Static mode uses the approved 1.16.244.0 profile. Dynamic mode checks instruction operands against that profile before publication. A missing, ambiguous or conflicting required observation blocks publication. Unobserved fields remain assumptions. The four pre-existing mesh checks appear separately under Layout.

The offline 1.16.244.0 comparison found 100 unique sites. Of 242 catalog entries, 3 had multiple matching observations (DynamicVerified), 21 had one (OperandMatched) and 218 had no instruction rule (ProfileOnly). These counts measure evidence for individual values only. A changed opcode or register can invalidate a rule even when a field has not moved. Review the affected function before changing a rule.

## Temporary storage

| Object | Plugin bytes | Observed minimum bytes | Native evidence on 1.16.244.0 |
| --- | ---: | ---: | --- |
| Search controller | 832 | 692 | Constructor ID 135671 stores four bytes at +0x2B0. Caller 134119 uses a larger shared stack frame. |
| Smoothing context | 256 | 168 | Destructor ID 133875 writes four bytes at +0xA4. Plugin copies also reach byte 0xD7. |
| Arc descriptor | 48 | 44 | ID 135701 reads four bytes at +0x28. |

An observed access establishes a lower bound. The complete allocation size, alignment, ownership and lifetime on other builds remain unproven. No substitute allocator was established. This release retains the original capacities.

## Reproduction

Run test.ps1 and tests/runtime/compare.ps1 with a matching executable and offset export. The comparison also supplies a synthetic version to the inspector to test dispatch. This uses the same executable and cannot establish compatibility with another binary.

The standalone probe collects independent observations even if a parent ID is missing. It reads the current PE image and the runtime-specific database. It never publishes results to a gameplay provider. Check the report for missing IDs, ambiguous sites, rejected operands and remaining profile assumptions. A loader rejection before entry requires checking sfse.log.
