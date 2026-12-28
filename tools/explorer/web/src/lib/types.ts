export interface OverviewStats {
  moduleCount: number;
  fileCount: number;
  lineCount: number;
  tuCount: number;
  symbolCount: number;
  classCount: number;
  functionCount: number;
  retailTaggedCount: number;
  iniKeyCount: number;
  iniSectionCount: number;
  clangErrors: number;
}

export interface GroupInfo {
  label: string;
  order: number;
}

export interface ProcessInfo {
  id: string;
  name: string;
  entryModule: string;
  description: string;
  linkedModules: string[];
  dacomLibraries: string[];
  runtimeLoadedModules: string[];
  staticLibraries: string[];
}

export interface ModuleDepSummary {
  target: string;
  kinds: string[];
  symbolRefCount: number;
}

export interface OverviewModule {
  name: string;
  kind: 'exe' | 'dll' | 'lib';
  group: string;
  summary: string;
  projectFile: string;
  sourceDir: string;
  isThirdParty: boolean;
  isResource: boolean;
  fileCount: number;
  lineCount: number;
  tuCount: number;
  symbolCount: number;
  classCount: number;
  retailBinary: string | null;
  retailImageBase: string | null;
  dependencies: ModuleDepSummary[];
  dependentCount: number;
}

export interface OverviewData {
  schemaVersion: number;
  generatedAt: string;
  gitCommit: string;
  stats: OverviewStats;
  groups: Record<string, GroupInfo>;
  processes: ProcessInfo[];
  modules: OverviewModule[];
  /** Number of symbols/<bucket>.json shards (data.ts, symbolBucket). */
  symbolBuckets: number;
}

export interface SubsystemNode {
  path: string;
  name: string;
  parent: string | null;
  fileCount: number;
  lineCount: number;
  directFiles: string[];
  children: string[];
}

export interface ModuleFileEntry {
  path: string;
  subsystem: string;
  lines: number;
  isHeader: boolean;
  isThirdParty: boolean;
  symbolCount: number;
}

export interface DepSymbolRef {
  symbolId: string;
  name: string;
  kind: string;
  count: number;
}

export interface ModuleDepDetail {
  target?: string;
  source?: string;
  kinds: string[];
  symbolRefCount: number;
  topSymbols: DepSymbolRef[];
}

export interface ModuleSymbolSummary {
  symbolId: string;
  name: string;
  kind: string;
  file: string;
  line: number;
  refCount: number;
  methodCount?: number;
  fieldCount?: number;
  baseCount?: number;
  derivedCount?: number;
  retailAddress?: string | null;
}

export interface RetailBaseInfo {
  retailBinary: string;
  imageBase: number;
  imageBaseHex: string;
  end: number;
  endHex: string;
  endEstimated: boolean;
  aliases: string[];
}

export interface ModuleDetail {
  schemaVersion: number;
  name: string;
  kind: 'exe' | 'dll' | 'lib';
  group: string;
  summary: string;
  projectFile: string;
  sourceDir: string;
  isThirdParty: boolean;
  isResource: boolean;
  fileCount: number;
  ownFileCount: number;
  lineCount: number;
  tuCount: number;
  symbolCount: number;
  retail: RetailBaseInfo | null;
  subsystems: SubsystemNode[];
  files: ModuleFileEntry[];
  topClasses: ModuleSymbolSummary[];
  symbols: ModuleSymbolSummary[];
  outgoingDeps: ModuleDepDetail[];
  incomingDeps: ModuleDepDetail[];
}

export interface SourceLoc {
  file: string;
  line: number;
  col: number;
}

export interface BaseEntry {
  symbolId: string | null;
  name: string;
  module: string | null;
  external: boolean;
  access: string;
}

export interface DerivedEntry {
  symbolId: string;
  name: string;
  module: string;
}

export interface OverrideEntry {
  symbolId: string | null;
  name: string;
  module: string | null;
  external?: boolean;
}

export interface FieldMember {
  symbolId: string;
  name: string;
  type: string;
  access: string;
  static: boolean;
  offset: number | null;
  line: number;
  doc?: string;
}

export interface MethodMember {
  symbolId: string;
  name: string;
  displayName: string;
  returnType: string;
  access: string;
  virtual: boolean;
  pureVirtual: boolean;
  static: boolean;
  const: boolean;
  kind: string;
  definition: SourceLoc | null;
  retailAddress: string | null;
  doc?: string;
}

export interface NestedTypeMember {
  symbolId: string;
  name: string;
  kind: string;
  access: string;
}

export interface EnumeratorMember {
  symbolId: string;
  name: string;
  value: number | null;
  line: number;
}

export interface UsedByEntry {
  file: string;
  module: string;
  count: number;
  lines: number[];
}

export interface SymbolRecord {
  id: string;
  typeSymbolId?: string;
  name: string;
  qualifiedName: string;
  kind: string;
  module: string;
  isThirdParty: boolean;
  parentId: string | null;
  declaration: SourceLoc;
  definition: SourceLoc | null;
  body: [number, number] | null;
  access: string | null;
  virtual: boolean;
  pureVirtual: boolean;
  static: boolean;
  const: boolean;
  type: string;
  returnType: string;
  displayName: string;
  offset: number | null;
  size: number | null;
  enumValue: number | null;
  retailAddress: string | null;
  docComment?: string;
  bases: BaseEntry[];
  derived: DerivedEntry[];
  overrides: OverrideEntry[];
  overriddenBy: DerivedEntry[];
  fields: FieldMember[];
  methods: MethodMember[];
  nestedTypes: NestedTypeMember[];
  enumerators: EnumeratorMember[];
  usedBy: UsedByEntry[];
  refCount: number;
  guides: { slug: string; title: string }[];
}

export interface FileOutlineEntry {
  symbolId: string;
  name: string;
  shortName: string;
  kind: string;
  line: number;
  isDefinition: boolean;
}

export type SourceFile = [path: string, module: string, lines: number];

export interface ExternalInfo {
  library: string;
  header: string;
  description: string;
  url?: string;
  signature: string;
}

export interface FileDetail {
  schemaVersion: number;
  path: string;
  module: string;
  subsystem: string;
  lines: number;
  isHeader: boolean;
  isThirdParty: boolean;
  docComment?: string;
  retailOrigin?: string | null;
  includes: string[];
  includedBy: string[];
  outline: FileOutlineEntry[];
  /** Guides that show the file in an excerpt or link to it (absent in older data). */
  guides?: { slug: string; title: string }[];
  spans: [number, number, number, string][];
  externals?: [number, number, number, string][];
  externalInfo?: Record<string, ExternalInfo>;
  content: string;
}

export interface SearchItem {
  id: string;
  kind: string;
  name: string;
  shortName?: string;
  module: string;
  sub: string;
  target: string;
  section?: string;
  retail?: string;
  /** Place of an INI key or section in the INI browser as "file/section"; 1: at several places. */
  iniPage?: string | 1;
}

/**
 * A search shard as written: rows [kind, module, name, target, sub, shortName, retail, iniPage] with
 * kind, module and the file of a [file, line] sub as indexes into the tables; 0 marks a value
 * derived from another column (see data.ts, expandSearchItems).
 */
export interface SearchShard {
  kinds: string[];
  modules: string[];
  files: string[];
  rows: [number, number, string, string | 0, string | 0 | [number, number], (string | 0 | null)?, (string | null)?, (string | 1)?][];
}

/** The data files of the INI browser with the names of their sections and keys (data/ini/index.json). */
export interface IniBrowserIndex {
  keys: number;
  topics: { title: string; files: IniBrowserEntry[] }[];
}

export interface IniBrowserEntry {
  id: string;
  /** File names, separated by commas. */
  name: string;
  path: string;
  title: string;
  /** The names of the keys of each table. */
  groups: string[][];
  /** Name of a section, its tables as indexes into `groups`, and other names of the section. */
  sections: [name: string, groups: number[], aliases?: string[]][];
  /** Pages of the reference that describe the file. */
  documents: string[];
  decompOnly?: boolean;
}

/** One data file of the INI browser (data/ini/<id>.json). */
export interface IniFile {
  id: string;
  name: string;
  path: string;
  title: string;
  decompOnly?: boolean;
  /** The key that names this file. */
  namedBy?: [file: string, section: string, key: string];
  groups: IniGroup[];
  sections: IniSection[];
}

/** One key table of the reference. Several sections can share it. */
export interface IniGroup {
  title: string;
  document: string;
  anchor: string;
  rows: IniRow[];
}

export interface IniSection {
  name: string;
  groups: number[];
  aliases?: string[];
  label?: string;
  decompOnly?: boolean;
  /** Heading of the reference for a section without keys. */
  reference?: [document: string, anchor: string];
}

export interface IniRow {
  keys: string[];
  /** Other spellings that the game accepts. */
  also?: string[];
  /** First column of the reference when it says more than the names. */
  label?: string;
  type?: string;
  values?: string;
  default?: string;
  meaning?: string;
  /** Other columns of the reference. */
  more?: [title: string, text: string][];
  readers?: [file: string, line: number, functionName: string, functionId: string][];
  noEffect?: boolean;
  decompOnly?: boolean;
  /** The sections, or the files, that the value names. */
  links?: [file: string, section: string][];
}

export interface RetailFunctionEntry {
  address: number;
  hex: string;
  symbolId: string;
  name: string;
  file: string;
  line: number;
}

export interface RetailIndex {
  totalFunctionsTagged: number;
  bases: Record<string, RetailBaseInfo>;
  byModule: Record<string, RetailFunctionEntry[]>;
}

export interface RetailMatchResult {
  module: string;
  retailBinary: string;
  queryAddress: string;
  offset: string;
  match: RetailFunctionEntry | null;
  delta: number | null;
  matchedBy: 'function_start';
}

export interface IniOccurrence {
  section: string | null;
  sectionInferred?: boolean;
  module: string;
  file: string;
  line: number;
  functionId: string | null;
  functionName: string | null;
  targetMember: string | null;
  parser: string;
}

export interface IniKeyItem {
  id: string;
  kind: 'section' | 'key';
  name: string;
  sections: string[];
  parsers: string[];
  occurrences: IniOccurrence[];
}

export interface IniIndex {
  extracted: boolean;
  disclaimer: string;
  totalOccurrences: number;
  uniqueSections: number;
  uniqueKeys: number;
  items: IniKeyItem[];
}

export interface GuideIndexEntry {
  slug: string;
  title: string;
  summary: string;
  cover?: string | null;
  audience: string[];
  tags: string[];
  pipelineTest: boolean;
  dependsOn: string[];
  symbolCount: number;
  symbols: string[];
}

export interface GuideIndex {
  schemaVersion: number;
  guides: GuideIndexEntry[];
}

export interface GuideMarkdownBlock {
  type: 'markdown';
  content: string;
}

export interface GuideExcerptBlock {
  type: 'excerpt';
  anchor: string;
  symbolId: string | null;
  symbolName: string;
  module: string;
  file: string;
  startLine: number;
  endLine: number;
  code: string;
  caption?: string;
  /** A data file outside the projects: the Explorer has no page for it. */
  noPage?: boolean;
}

export interface GuideMermaidAnchor {
  kind: 'symbol' | 'file';
  target: string;
  name: string;
  module: string;
}

export interface GuideMissionBranchBlock {
  type: 'mission-branch';
  code: string;
  name: string;
  target: string;
  radius: number;
  objective: string;
  watched: string;
  branches: { name: string; state: 'ON' | 'OFF'; caption: string }[];
}

export interface GuideMermaidBlock {
  type: 'mermaid';
  code: string;
  anchors: Record<string, GuideMermaidAnchor>;
}

export interface GuideMediaSymbol {
  symbolId: string;
  name: string;
  module: string;
}

export interface GuideMediaBlock {
  type: 'media';
  mediaKind: 'image' | 'video';
  src: string;
  alt: string;
  caption?: string;
  recipe?: string;
  symbols: GuideMediaSymbol[];
  /** Pixel size from the file header; absent for formats the generator does not read. */
  width?: number;
  height?: number;
}

export interface GuideFrameSummary {
  drawCount: number;
  stageCount: number;
  width: number;
  height: number;
}

export interface GuideFrameBlock {
  type: 'frame';
  src: string;
  caption?: string;
  recipe?: string;
  initialStage?: string;
  summary: GuideFrameSummary;
}

export interface FrameCaptureMeta {
  scenario: string;
  frameIndex: number;
  width: number;
  height: number;
  thumbWidth: number;
  thumbHeight: number;
  pixelFormat: string;
  final: string;
  assemblyVideo: string | null;
  drawCount: number;
  stageCount: number;
}

export interface FrameStage {
  id: string;
  index: number;
  label: string;
  kind: string;
  reason: string;
  firstDraw: number;
  lastDraw: number;
  image: string;
  dominantCallers: string[];
}

export interface FrameTextureBinding {
  stage: number;
  handle: string;
  width: number;
  height: number;
  format: string;
  name: string | null;
}

export interface FrameTransforms {
  world: number | null;
  view: number | null;
  projection: number | null;
}

export interface FrameStackEntry {
  module: string;
  function: string;
  file: string | null;
  line: number | null;
  symbolId: string | null;
}

export interface FrameDraw {
  n: number;
  stage: string;
  api: string;
  prim: string;
  primCount: number;
  vertexCount: number | null;
  indexCount: number | null;
  fvf: string | null;
  state: Record<string, string | number | boolean>;
  stateDelta: Record<string, string | number | boolean>;
  textures: FrameTextureBinding[];
  transforms: FrameTransforms;
  viewport: number[] | null;
  stack: FrameStackEntry[];
  thumb: string;
  mask: string;
  changedPixels: number;
  bbox: [number, number, number, number] | null;
}

export interface FrameEvent {
  afterDraw: number;
  type: string;
  flags?: string;
  color?: string;
  z?: number;
  value?: unknown;
}

export interface FrameCaptureData {
  schemaVersion: number;
  kind: 'fl-frame-capture';
  capture: FrameCaptureMeta;
  stages: FrameStage[];
  draws: FrameDraw[];
  events: FrameEvent[];
  matrices: number[][];
}

export type GuideBlock =
  | GuideMarkdownBlock
  | GuideExcerptBlock
  | GuideMermaidBlock
  | GuideMissionBranchBlock
  | GuideMediaBlock
  | GuideFrameBlock;

export interface DocumentEntry {
  sourcePath: string;
  title: string;
}

export interface GuideDetail {
  isDoc?: boolean;
  schemaVersion: number;
  slug: string;
  sourcePath: string;
  title: string;
  summary: string;
  cover?: string | null;
  schematic?: string | null;
  audience: string[];
  tags: string[];
  pipelineTest: boolean;
  dependsOn: string[];
  symbols: { symbolId: string; name: string; module: string; kind: string }[];
  linkedSymbols: string[];
  blocks: GuideBlock[];
}

// ---------- Versions of the published site (data/versions.json) ----------
export interface SiteVersion {
  name: string;
  /** Heading of the version in the selector. */
  group: string;
  /** Address of the version, relative to this one. */
  url: string;
}

export interface SiteVersions {
  /** The branch or tag that this version was built from. */
  current: string;
  /** Empty when the site has one version. */
  versions: SiteVersion[];
}

// ---------- Atlas (docs/atlas/, written by the generator into data/atlas/) ----------

export interface AtlasRef {
  kind: 'symbol' | 'file';
  target: string;
  name: string;
  module: string;
  symbolKind: string;
  icon?: string;
  /** Markdown with links resolved. */
  note: string;
}

export interface AtlasSubjectRef {
  slug: string;
  title: string;
  icon: string;
}

export interface AtlasLinkRef extends AtlasSubjectRef {
  summary: string;
}

export interface AtlasIndex {
  schemaVersion: number;
  subjects: { slug: string; title: string; summary: string; icon: string; trailCount: number; startCount: number }[];
  trails: { slug: string; title: string; summary: string; icon: string; stepCount: number; subjects: AtlasSubjectRef[] }[];
  trees: {
    slug: string;
    title: string;
    summary: string;
    icon: string;
    nodeCount: number;
    rootName: string;
    subjects: AtlasSubjectRef[];
  }[];
  modules: string[];
}

export interface AtlasSubject {
  slug: string;
  sourcePath: string;
  title: string;
  summary: string;
  icon: string;
  intro: string;
  startHere: AtlasRef[];
  places: { module: string; text: string }[];
  dataFiles: { path: string; sections: { name: string; id: string }[]; text: string }[];
  guides: { slug: string; title: string }[];
  trails: AtlasLinkRef[];
  trees: AtlasLinkRef[];
}

export interface AtlasTrailStep {
  title: string;
  text: string;
  excerpt: GuideExcerptBlock | null;
}

export interface AtlasTrail {
  slug: string;
  sourcePath: string;
  title: string;
  summary: string;
  icon: string;
  intro: string;
  subjects: AtlasSubjectRef[];
  steps: AtlasTrailStep[];
}

export interface AtlasTreeNode {
  symbolId: string;
  name: string;
  qualifiedName: string;
  module: string;
  file: string;
  line: number;
  icon: string;
  note: string;
  children: AtlasTreeNode[];
}

export interface AtlasTree {
  slug: string;
  sourcePath: string;
  title: string;
  summary: string;
  icon: string;
  intro: string;
  subjects: AtlasSubjectRef[];
  root: AtlasTreeNode;
  nodeCount: number;
}

export interface AtlasModuleIntro {
  module: string;
  sourcePath: string;
  intro: string;
  entries: AtlasRef[];
  subjects: AtlasSubjectRef[];
}

/** Icon, first subject slug and every subject slug per symbol id. */
export type AtlasSymbolIcons = Record<string, [string, string | null, string[]?]>;
