// X-macro contract. Values are the reviewed 244 profile, never permission to use an unknown layout.

// Form (R)
ABI_FIELD(Offset, FormFlags, 0x20, Physics)
ABI_FIELD(Offset, FormId, 0x28, Physics)
ABI_FIELD(Offset, FormType, 0x2E, Physics)

// Reference (R)
ABI_FIELD(Offset, ReferenceAngles, 0x80, Physics)
ABI_FIELD(Offset, ReferencePosition, 0x8C, Physics)
ABI_FIELD(Offset, ReferenceBase, 0x98, Physics)
ABI_FIELD(Offset, ReferenceParentCell, 0xB0, Physics)

// BaseObject (R)
ABI_FIELD(Offset, BaseObjectMin, 0x50, Physics)
ABI_FIELD(Offset, BaseObjectMax, 0x5C, Physics)
ABI_FIELD(Offset, BaseObjectEmbedded, 0x130, Physics)

// Cell (R)
ABI_FIELD(Offset, CellFlags, 0x48, Physics)
ABI_FIELD(Offset, CellExtras, 0x50, Physics)
ABI_FIELD(Offset, CellDescriptor, 0x58, Physics)

// Interior (R)
ABI_FIELD(Offset, InteriorKind, 0x68, Requests)

// Actor (R)
ABI_FIELD(Offset, ActorMovement, 0xF0, Runtime)
ABI_FIELD(Offset, ActorProcess, 0x228, Runtime)
ABI_FIELD(Offset, ActorController, 0x240, Runtime)

// Controller (R)
ABI_FIELD(Offset, ControllerActor, 0xB8, Runtime)

// Process (R)
ABI_FIELD(Offset, ProcessMid, 0x08, Runtime)
ABI_FIELD(Offset, ProcessPackageSlot, 0x18, Runtime)
ABI_FIELD(Offset, ProcessPackage, 0x20, Runtime)

// Mid (R)
ABI_FIELD(Offset, MidOnceSlot, 0x38, Sandbox)
ABI_FIELD(Offset, MidOncePackage, 0x40, Sandbox)
ABI_FIELD(Offset, MidCurrentFurniture, 0x424, Sandbox)
ABI_FIELD(Offset, MidOccupiedFurniture, 0x428, Sandbox)
ABI_FIELD(Offset, MidPhysicsController, 0x458, Sandbox)

// TaskSlot (R)
ABI_FIELD(Offset, TaskSlotTarget, 0x18, Runtime)
ABI_FIELD(Offset, TaskSlotProcedure, 0x1C, Runtime)

// Follower (R)
ABI_FIELD(Offset, FollowerOwner, 0x10, Routes)
ABI_FIELD(Offset, FollowerInterface, 0x30, Routes)
ABI_FIELD(Offset, FollowerActive, 0x238, Routes)
ABI_FIELD(Offset, FollowerSolution, 0x240, Routes)
ABI_FIELD(Offset, FollowerPending, 0x248, Routes)

// Travel (R)
ABI_FIELD(Offset, TravelState, 0x30, Routes)

// Request (R)
ABI_FIELD(Offset, RequestStart, 0x18, Requests)
ABI_FIELD(Offset, RequestGoal, 0x60, Requests)
ABI_FIELD(Offset, RequestRadius, 0x148, Requests)

// SearchContext (R)
ABI_FIELD(Offset, SearchContextRequest, 0x38, Search)
ABI_FIELD(Offset, SearchContextOutput, 0x40, Search)

// Solution (RW)
ABI_FIELD(Offset, SolutionCount, 0x90, Search)
ABI_FIELD(Offset, SolutionCapacity, 0x94, Search)
ABI_FIELD(Offset, SolutionPoints, 0x98, Search)
ABI_FIELD(Offset, SolutionPartial, 0xA4, Search)
ABI_FIELD(Offset, SolutionMode, 0xB4, Search)

// PathPoint (R)
ABI_FIELD(Offset, PathPointLocation, 0x00, Routes)

// SearchControl (N)
ABI_FIELD(Offset, SearchControlLimits, 0x90, Search)
ABI_FIELD(Offset, SearchControlExclusions, 0x238, Search)

// GraphArray (RW)
ABI_FIELD(Offset, GraphArraySize, 0x00, Search)
ABI_FIELD(Offset, GraphArrayCapacity, 0x04, Search)
ABI_FIELD(Offset, GraphArrayArena, 0x08, Search)
ABI_FIELD(Offset, GraphArrayData, 0x10, Search)

// GraphKey (RW)
ABI_FIELD(Offset, GraphKeyMesh, 0x00, Search)
ABI_FIELD(Offset, GraphKeyFace, 0x08, Search)
ABI_FIELD(Offset, GraphKeySide, 0x10, Search)
ABI_FIELD(Offset, GraphKeyTail, 0x14, Search)

// GraphNode (RW)
ABI_FIELD(Offset, GraphNodeMesh, 0x00, Search)
ABI_FIELD(Offset, GraphNodeFace, 0x08, Search)
ABI_FIELD(Offset, GraphNodeXyz, 0x10, Search)
ABI_FIELD(Offset, GraphNodeTail, 0x1C, Search)

// SmoothScratch (N)
ABI_FIELD(Offset, SmoothScratchInlineStorage, 0x10, Smoothing)
ABI_FIELD(Offset, SmoothScratchCopiedRegion, 0xBC, Smoothing)

// SmoothBuilder (R)
ABI_FIELD(Offset, SmoothBuilderChain, 0x378, Smoothing)
ABI_FIELD(Offset, SmoothBuilderList0, 0x390, Smoothing)
ABI_FIELD(Offset, SmoothBuilderList1, 0x3A8, Smoothing)
ABI_FIELD(Offset, SmoothBuilderList2, 0x3C0, Smoothing)
ABI_FIELD(Offset, SmoothBuilderList3, 0x3D8, Smoothing)
ABI_FIELD(Offset, SmoothBuilderFirst, 0x3F0, Smoothing)
ABI_FIELD(Offset, SmoothBuilderSecond, 0x3F8, Smoothing)

// SmoothNode (R)
ABI_FIELD(Offset, SmoothNodeType, 0x00, Smoothing)
ABI_FIELD(Offset, SmoothNodePosition, 0x04, Smoothing)
ABI_FIELD(Offset, SmoothNodeRadius, 0x10, Smoothing)
ABI_FIELD(Offset, SmoothNodeMesh, 0x18, Smoothing)
ABI_FIELD(Offset, SmoothNodeFace, 0x20, Smoothing)
ABI_FIELD(Offset, SmoothNodeLinkA, 0x38, Smoothing)
ABI_FIELD(Offset, SmoothNodeFrom, 0x48, Smoothing)
ABI_FIELD(Offset, SmoothNodeLinkB, 0x60, Smoothing)
ABI_FIELD(Offset, SmoothNodeTo, 0x70, Smoothing)

// ArcDescriptor (N)
ABI_FIELD(Offset, ArcDescriptorRadius, 0x28, Smoothing)

// ArcInputs (R)
ABI_FIELD(Offset, ArcInputsCornerRadius, 0x0C, Smoothing)

// WidthInput (R)
ABI_FIELD(Offset, WidthInputWidth, 0x2C, Smoothing)

// View (R)
ABI_FIELD(Offset, ViewVertexCount, 0x10, Smoothing)
ABI_FIELD(Offset, ViewVertices, 0x18, Smoothing)
ABI_FIELD(Offset, ViewFaceCount, 0x20, Smoothing)
ABI_FIELD(Offset, ViewFaces, 0x28, Smoothing)
ABI_FIELD(Offset, ViewGrid, 0xA0, Smoothing)
ABI_FIELD(Offset, ViewInfo, 0x198, Smoothing)
ABI_FIELD(Offset, ViewFlags, 0x1B0, Smoothing)
ABI_FIELD(Offset, ViewFormat, 0x1B6, Smoothing)

// MeshInfo (R)
ABI_FIELD(Offset, MeshInfoIdentity, 0xB8, Routes)

// BuilderMesh (RW)
ABI_FIELD(Offset, BuilderMeshView, 0x40, Mesh)
ABI_FIELD(Offset, BuilderMeshVertexCount, 0x50, Mesh)
ABI_FIELD(Offset, BuilderMeshTriangleArray, 0x60, Mesh)

// NativeHeader (RW)
ABI_FIELD(Offset, NativeHeaderCount, 0x00, Mesh)
ABI_FIELD(Offset, NativeHeaderCapacity, 0x04, Mesh)
ABI_FIELD(Offset, NativeHeaderEntries, 0x08, Mesh)

// Vertex (R)
ABI_FIELD(Offset, VertexCoordinates, 0x00, Mesh)
ABI_FIELD(Offset, VertexFlags, 0x0C, Mesh)

// Triangle (RW)
ABI_FIELD(Offset, TriangleVertices, 0x00, Mesh)
ABI_FIELD(Offset, TriangleNeighbors, 0x06, Mesh)
ABI_FIELD(Offset, TriangleHeight, 0x0C, Mesh)
ABI_FIELD(Offset, TriangleFlags, 0x10, Mesh)
ABI_FIELD(Offset, TriangleExtra, 0x14, Mesh)

// Grid (N)
ABI_FIELD(Offset, GridSide, 0x00, Mesh)
ABI_FIELD(Offset, GridStepX, 0x04, Mesh)
ABI_FIELD(Offset, GridStepY, 0x08, Mesh)
ABI_FIELD(Offset, GridLow, 0x0C, Mesh)
ABI_FIELD(Offset, GridHigh, 0x18, Mesh)
ABI_FIELD(Offset, GridBuckets, 0x28, Mesh)

// BuildJob (R)
ABI_FIELD(Offset, BuildJobCount, 0x08, Mesh)
ABI_FIELD(Offset, BuildJobEntries, 0x10, Mesh)

// Component (R)
ABI_FIELD(Offset, ComponentRunCount, 0x00, Physics)
ABI_FIELD(Offset, ComponentRuns, 0x08, Physics)
ABI_FIELD(Offset, ComponentRecord, 0x60, Physics)

// MeshRecord (R)
ABI_FIELD(Offset, MeshRecordReady, 0x18, Physics)
ABI_FIELD(Offset, MeshRecordMesh, 0x30, Physics)

// Run (RW)
ABI_FIELD(Offset, RunPrimary, 0x78, Physics)
ABI_FIELD(Offset, RunSecondary, 0x88, Physics)
ABI_FIELD(Offset, RunDeferred, 0xA0, Physics)

// Obstacle (RW)
ABI_FIELD(Offset, ObstacleReferences, 0x08, Physics)
ABI_FIELD(Offset, ObstacleBody, 0x28, Physics)
ABI_FIELD(Offset, ObstacleOrigin, 0x40, Physics)
ABI_FIELD(Offset, ObstacleAxisX, 0x90, Physics)
ABI_FIELD(Offset, ObstacleAxisY, 0xA0, Physics)
ABI_FIELD(Offset, ObstacleLocalMin, 0xE0, Physics)
ABI_FIELD(Offset, ObstacleLocalMax, 0xF0, Physics)
ABI_FIELD(Offset, ObstacleMeshMin, 0x100, Physics)
ABI_FIELD(Offset, ObstacleMeshMax, 0x110, Physics)

// NodeTransform (R)
ABI_FIELD(Offset, NodeTransformMatrix, 0x80, Physics)
ABI_FIELD(Offset, NodeTransformOrigin, 0xB0, Physics)
ABI_FIELD(Offset, NodeTransformScale, 0xBC, Physics)

// Layer (R)
ABI_FIELD(Offset, LayerFlags, 0x40, Physics)

// ExtraList (R)
ABI_FIELD(Offset, ExtraListHead, 0x08, Physics)

// ExtraRecord (R)
ABI_FIELD(Offset, ExtraRecordNext, 0x08, Recovery)
ABI_FIELD(Offset, ExtraRecordWorldCandidate1, 0x18, Recovery)
ABI_FIELD(Offset, ExtraRecordWorldCandidate2, 0x20, Recovery)
ABI_FIELD(Offset, ExtraRecordWorldCandidate3, 0x28, Recovery)

// PhysicsController (R)
ABI_FIELD(Offset, PhysicsControllerAlternate, 0x4D0, Physics)
ABI_FIELD(Offset, PhysicsControllerRigid, 0x4E8, Physics)

// PhysicsPart (R)
ABI_FIELD(Offset, PhysicsPartInterface, 0x40, Physics)

// Rigid (R)
ABI_FIELD(Offset, RigidOwner, 0xB0, Physics)

// PhysicsOwner (R)
ABI_FIELD(Offset, PhysicsOwnerWorld, 0x9B0, Physics)

// World (R)
ABI_FIELD(Offset, WorldPhysics, 0x50, Recovery)

// Physics (R)
ABI_FIELD(Offset, PhysicsIface, 0x20, Physics)

// BodyInterface (R)
ABI_FIELD(Offset, BodyInterfaceTable, 0x18, Physics)
ABI_FIELD(Offset, BodyInterfaceCount, 0x20, Physics)

// BodyRow (R)
ABI_FIELD(Offset, BodyRowTransform, 0x00, Physics)
ABI_FIELD(Offset, BodyRowId, 0x50, Physics)
ABI_FIELD(Offset, BodyRowStatus, 0x54, Physics)
ABI_FIELD(Offset, BodyRowShape, 0x78, Physics)
ABI_FIELD(Offset, BodyRowFilter, 0x8C, Physics)
ABI_FIELD(Offset, BodyRowUser, 0x98, Physics)

// PackBody (R)
ABI_FIELD(Offset, PackBodySystem, 0x20, Physics)
ABI_FIELD(Offset, PackBodyIndex, 0x28, Physics)

// PackSystem (R)
ABI_FIELD(Offset, PackSystemFallback, 0x10, Physics)
ABI_FIELD(Offset, PackSystemData, 0x18, Physics)

// PackData (R)
ABI_FIELD(Offset, PackDataRows, 0x38, Physics)
ABI_FIELD(Offset, PackDataCount, 0x40, Physics)

// CompressedShape (R)
ABI_FIELD(Offset, CompressedShapeTree, 0x40, Physics)

// ShapeTree (R)
ABI_FIELD(Offset, ShapeTreeLow, 0x30, Physics)
ABI_FIELD(Offset, ShapeTreeHigh, 0x40, Physics)
ABI_FIELD(Offset, ShapeTreeSections, 0x60, Physics)
ABI_FIELD(Offset, ShapeTreePrimitives, 0x70, Physics)
ABI_FIELD(Offset, ShapeTreeIndices, 0x80, Physics)
ABI_FIELD(Offset, ShapeTreePacked, 0x90, Physics)
ABI_FIELD(Offset, ShapeTreeShared, 0xA0, Physics)

// Convex (R)
ABI_FIELD(Offset, ConvexRadius, 0x20, Physics)
ABI_FIELD(Offset, ConvexBlock, 0x3C, Physics)

// Scaled (R)
ABI_FIELD(Offset, ScaledChild, 0x38, Physics)
ABI_FIELD(Offset, ScaledScale, 0x40, Physics)
ABI_FIELD(Offset, ScaledBias, 0x50, Physics)

// CompoundChild (R)
ABI_FIELD(Offset, CompoundChildOrientation, 0x00, Physics)
ABI_FIELD(Offset, CompoundChildTranslation, 0x10, Physics)
ABI_FIELD(Offset, CompoundChildFlags, 0x1C, Physics)
ABI_FIELD(Offset, CompoundChildScale, 0x20, Physics)
ABI_FIELD(Offset, CompoundChildInfo, 0x2C, Physics)
ABI_FIELD(Offset, CompoundChildShape, 0x30, Physics)
ABI_FIELD(Offset, CompoundChildExtra, 0x38, Physics)

// Wander (RW)
ABI_FIELD(Offset, WanderTimer, 0x10, Sandbox)
ABI_FIELD(Offset, WanderRadius, 0x14, Sandbox)
ABI_FIELD(Offset, WanderHeightBand, 0x18, Sandbox)
ABI_FIELD(Offset, WanderUpper, 0x1C, Sandbox)
ABI_FIELD(Offset, WanderRequest, 0x20, Sandbox)
ABI_FIELD(Offset, WanderStep, 0x30, Sandbox)

// SandboxParent (RW)
ABI_FIELD(Offset, SandboxParentBand, 0xA8, Sandbox)

// WarpAgent (R)
ABI_FIELD(Offset, WarpAgentDestination, 0x38, Recovery)
ABI_FIELD(Offset, WarpAgentActor, 0x70, Recovery)
ABI_FIELD(Offset, WarpAgentState, 0x98, Recovery)
ABI_FIELD(Offset, WarpAgentFailures, 0x9C, Recovery)
ABI_FIELD(Offset, WarpAgentForced, 0xA8, Recovery)

// Destination (RW)
ABI_FIELD(Offset, DestinationXyz, 0x00, Recovery)
ABI_FIELD(Offset, DestinationInfo, 0x10, Recovery)
ABI_FIELD(Offset, DestinationFace, 0x20, Recovery)

// NeighborFrame (R)
ABI_FIELD(Offset, NeighborFrameReturn, 0x78, Mesh)
ABI_FIELD(Offset, NeighborFrameSavedRegister, 0x88, Mesh)
ABI_FIELD(Offset, NeighborFrameSide, 0x120, Mesh)

// BuildContext (R)
ABI_FIELD(Offset, BuildContextJob, 0x08, Mesh)

// BuildHeader (R)
ABI_FIELD(Offset, BuildHeaderCount, 0x00, Mesh)
ABI_FIELD(Offset, BuildHeaderEntries, 0x10, Mesh)

// SearchEndpoint (R)
ABI_FIELD(Offset, SearchEndpointInfo, 0x10, Search)
ABI_FIELD(Offset, SearchEndpointFace, 0x20, Search)

// SmoothState (R)
ABI_FIELD(Offset, SmoothStateTarget, 0x10, Smoothing)
ABI_FIELD(Offset, SmoothStateIndex, 0x18, Smoothing)
ABI_FIELD(Offset, SmoothStateDirections, 0x20, Smoothing)
ABI_FIELD(Offset, SmoothStateParent, 0xA0, Smoothing)

// PackedArray (R)
ABI_FIELD(Offset, PackedArrayData, 0x00, Physics)
ABI_FIELD(Offset, PackedArrayCount, 0x08, Physics)
ABI_FIELD(Offset, PackedArrayCapacity, 0x0C, Physics)

// PackedSection (R)
ABI_FIELD(Offset, PackedSectionOffset, 0x30, Physics)
ABI_FIELD(Offset, PackedSectionStep, 0x3C, Physics)
ABI_FIELD(Offset, PackedSectionPacked, 0x48, Physics)
ABI_FIELD(Offset, PackedSectionShared, 0x4C, Physics)
ABI_FIELD(Offset, PackedSectionPrim, 0x50, Physics)
ABI_FIELD(Offset, PackedSectionRun, 0x54, Physics)
ABI_FIELD(Offset, PackedSectionNPacked, 0x58, Physics)
ABI_FIELD(Offset, PackedSectionNPrim, 0x59, Physics)

// Compound (R)
ABI_FIELD(Offset, CompoundChildren, 0x40, Physics)

// LOD (R)
ABI_FIELD(Offset, LODAlternatives, 0x40, Physics)

// Location (R)
ABI_FIELD(Offset, LocationXyz, 0x00, Requests)
ABI_FIELD(Offset, LocationOrigin, 0x0C, Requests)

// ArcVtable (R)
ABI_FIELD(VtableSlot, ArcVtableCall, 0x10, Smoothing)

// WarpVtable (R)
ABI_FIELD(VtableSlot, WarpVtableFunction, 0x08, Recovery)
ABI_FIELD(VtableSlot, WarpVtableCallback, 0x38, Recovery)

// ObstacleVtable (R)
ABI_FIELD(VtableSlot, ObstacleVtableDestroy, 0x08, Physics)

// Direct member accesses establish lower bounds only. Native callees may access additional bytes.
ABI_FIELD(Offset, SearchControllerLastObservedFloat, 0x2B0, Search)
ABI_FIELD(Offset, SmoothingLastObservedWord, 0xA4, Smoothing)

// Explicit native storage contracts. Buffer sizes are provisioned capacities, not measured object extents.
ABI_FIELD(Size, SearchController, 0x340, Search)
ABI_FIELD(Size, SmoothingContext, 0x100, Smoothing)
ABI_FIELD(Size, ArcDescriptor, 0x30, Smoothing)
ABI_FIELD(Size, Detailed, 0x10, Routes)
ABI_FIELD(Stride, GraphKey, 0x18, Search)
ABI_FIELD(Stride, GraphNode, 0x20, Search)
ABI_FIELD(Stride, Triangle, 0x18, Mesh)
ABI_FIELD(Stride, Vertex, 0x10, Mesh)
ABI_FIELD(Stride, PathPoint, 0x58, Routes)
ABI_FIELD(Stride, BodyRow, 0xB0, Physics)
ABI_FIELD(Stride, Component, 0x98, Mesh)
ABI_FIELD(Stride, Run, 0xB0, Mesh)
ABI_FIELD(Stride, CompoundChild, 0x40, Physics)
ABI_FIELD(Stride, PackedSection, 0x60, Physics)
ABI_FIELD(Stride, GraphArray, 0x18, Search)
ABI_FIELD(Stride, NativeHeader, 0x10, Mesh)
ABI_FIELD(Size, DestinationPrefix, 0x10, Recovery)
