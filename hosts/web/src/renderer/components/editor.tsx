import {
  autocompletion,
  closeBrackets,
  closeBracketsKeymap,
  completionKeymap,
} from "@codemirror/autocomplete";
import { defaultKeymap, history, historyKeymap } from "@codemirror/commands";
import { bracketMatching, foldGutter, foldKeymap, indentOnInput } from "@codemirror/language";
import { lintKeymap } from "@codemirror/lint";
import { highlightSelectionMatches, searchKeymap } from "@codemirror/search";
import { EditorState, type Extension } from "@codemirror/state";
import {
  drawSelection,
  dropCursor,
  EditorView,
  highlightActiveLine,
  highlightActiveLineGutter,
  highlightSpecialChars,
  keymap,
  lineNumbers,
} from "@codemirror/view";
import { rosePineDawn } from "@fsegurai/codemirror-theme-bundle";
import { wgsl } from "@iizukak/codemirror-lang-wgsl";
import { useEffect, useLayoutEffect, useRef, useState } from "react";
import { Group, Panel, usePanelRef } from "react-resizable-panels";

import { useEngine, useEngineSnapshot } from "../engine/context";
import type { Selection } from "../engine/engine";
import { calculateDocInfo, type DocInfo, StatusBar } from "./editor/status-bar";
import { Toolbar, type ToolbarTab } from "./editor/toolbar";

type Callbacks = {
  onDocChanged: (source: string) => void;
  onSelectionChanged: (state: EditorState) => void;
};

const keyOf = (selection: Selection): string =>
  selection.kind === "pass" ? `pass:${selection.id}` : "common";

const createExtensions = (cb: Callbacks): Extension[] => [
  // A line number gutter
  lineNumbers(),
  // A gutter with code folding markers
  foldGutter(),
  // Replace non-printable characters with placeholders
  highlightSpecialChars(),
  // The undo history
  history(),
  // Replace native cursor/selection with our own
  drawSelection(),
  // Show a drop cursor when dragging over the editor
  dropCursor(),
  // Allow multiple cursors/selections
  EditorState.allowMultipleSelections.of(true),
  // Re-indent lines when typing specific input
  indentOnInput(),
  // Highlight matching brackets near cursor
  bracketMatching(),
  // Automatically close brackets
  closeBrackets(),
  // Load the autocompletion system
  autocompletion(),
  // Style the current line specially
  highlightActiveLine(),
  // Style the gutter for current line specially
  highlightActiveLineGutter(),
  // Highlight text that matches the selected text
  highlightSelectionMatches(),
  keymap.of([
    // Closed-brackets aware backspace
    ...closeBracketsKeymap,
    // A large set of basic bindings
    ...defaultKeymap,
    // Search-related keys
    ...searchKeymap,
    // Redo/undo keys
    ...historyKeymap,
    // Code folding bindings
    ...foldKeymap,
    // Autocompletion keys
    ...completionKeymap,
    // Keys related to the linter system
    ...lintKeymap,
  ]),

  // Used to disable active line background when something is selected
  EditorView.editorAttributes.compute(["selection"], (state) =>
    state.selection.ranges.some((range) => !range.empty)
      ? { class: "cm-mewo-hasSelection" }
      : { class: "" },
  ),

  EditorView.updateListener.of((update) => {
    if (update.docChanged) cb.onDocChanged(update.state.doc.toString());
    if (update.docChanged || update.selectionSet) cb.onSelectionChanged(update.state);
  }),

  EditorView.theme({
    "&": { height: "100%", backgroundColor: "var(--color-editor-bg)" },
    "&.cm-focused": { outline: "none" },
    ".cm-scroller": { overflow: "auto", fontFamily: "var(--font-code)", fontSize: "0.90rem" },
    ".cm-content": { cursor: "text" },
    ".cm-content, .cm-lineNumbers, .cm-foldGutter": { lineHeight: "1.4", fontSize: "inherit" },
    ".cm-gutters": {
      backgroundColor: "var(--color-editor-bg)",
      color: "var(--color-editor-line-number)",
      border: "none",
      paddingRight: "0",
    },
    ".cm-line.cm-activeLine": { backgroundColor: "var(--color-editor-line-active)" },
    "&.cm-mewo-hasSelection .cm-activeLine": { backgroundColor: "transparent" },
    ".cm-gutterElement.cm-activeLineGutter": {
      backgroundColor: "var(--color-editor-line-active)",
    },
    ".cm-matchingBracket, &.cm-focused .cm-matchingBracket, .cm-selectionMatch": {
      backgroundColor: "var(--color-editor-match)",
      outline: "none",
    },
    "&.cm-focused > .cm-scroller > .cm-selectionLayer .cm-selectionBackground, .cm-selectionBackground, .cm-content ::selection":
      {
        background: "var(--color-editor-selection)",
      },
    ".cm-foldGutter .cm-gutterElement": { cursor: "default" },
    ".cm-foldGutter .cm-gutterElement:has(> span)": { cursor: "pointer" },
  }),

  wgsl(),
  rosePineDawn,
];

const Editor = () => {
  const engine = useEngine();
  const { passes, selection } = useEngineSnapshot();

  const parentRef = useRef<HTMLDivElement>(null);
  const viewRef = useRef<EditorView | null>(null);
  const statesRef = useRef(new Map<string, EditorState>());
  const selectionRef = useRef<Selection | null>(null);
  const toolbarContentRef = useRef<HTMLDivElement>(null);

  const toolbarPanelRef = usePanelRef();
  const statusBarRef = usePanelRef();

  const [docInfo, setDocInfo] = useState<DocInfo>({ line: 1, column: 1, length: 0 });
  const [tab, setTab] = useState<ToolbarTab>(null);
  const [showDiagnostics, setShowDiagnostics] = useState(false);
  const [extensions] = useState(() =>
    createExtensions({
      onDocChanged: (source) => {
        const selection = selectionRef.current;
        if (selection === null) return;

        if (selection.kind === "pass") {
          engine.editPassSource(selection.id, source);
        } else {
          engine.editCommonSource(source);
        }
      },
      onSelectionChanged: (state) => setDocInfo(calculateDocInfo(state)),
    }),
  );

  useEffect(() => {
    const view = new EditorView({ parent: parentRef.current! });
    viewRef.current = view;

    return () => {
      // Save the shown selection so a remount restores it
      if (selectionRef.current !== null)
        statesRef.current.set(keyOf(selectionRef.current), view.state);
      selectionRef.current = null;

      view.destroy();
      viewRef.current = null;
    };
  }, []);

  // Reconcile editor states with pass list, then show the active selection
  useEffect(() => {
    const view = viewRef.current!;
    const states = statesRef.current;

    // Save currently shown selection before reconciling
    if (selectionRef.current !== null) states.set(keyOf(selectionRef.current), view.state);

    const commonKey = keyOf({ kind: "common" });
    const alive = new Set<string>([commonKey]);
    for (const { id } of passes) {
      const passKey = keyOf({ kind: "pass", id });
      alive.add(passKey);

      if (!states.has(passKey))
        states.set(
          passKey,
          EditorState.create({ doc: engine.getCommittedPassSource(id), extensions }),
        );
    }

    if (!states.has(commonKey))
      states.set(
        commonKey,
        EditorState.create({ doc: engine.getCommittedCommonSource(), extensions }),
      );

    for (const key of states.keys()) if (!alive.has(key)) states.delete(key);

    // Switch selection only if active selection has changed
    if (selectionRef.current === null || keyOf(selection) !== keyOf(selectionRef.current)) {
      view.setState(states.get(keyOf(selection))!);
      setDocInfo(calculateDocInfo(view.state));
      selectionRef.current = selection;
    }
  }, [engine, extensions, passes, selection]);

  useLayoutEffect(() => {
    const panel = toolbarPanelRef.current;
    if (panel === null) return;

    if (tab === null) {
      panel.resize(36);
    } else {
      // Tab list (36px) + bottom border (1px) + open panel's content
      panel.resize(36 + 1 + toolbarContentRef.current!.offsetHeight);
    }
  }, [tab]);

  const toggleDiagnostics = (show: boolean) => {
    const panel = statusBarRef.current;
    if (panel === null) return;

    if (show) {
      panel.resize(96);
    } else {
      panel.collapse();
    }
  };

  return (
    <div className="flex h-full flex-col">
      <Group orientation="vertical">
        <Panel
          minSize={36}
          defaultSize={36}
          disabled={tab === null}
          panelRef={toolbarPanelRef}
          groupResizeBehavior="preserve-pixel-size"
          style={{ overflow: "hidden" }}
        >
          <Toolbar tab={tab} onTabChange={setTab} contentRef={toolbarContentRef} />
        </Panel>

        <Panel>
          <div className="h-full border-b border-b-border" ref={parentRef} />
        </Panel>

        <Panel
          collapsible
          collapsedSize={37}
          minSize={96}
          defaultSize={37}
          panelRef={statusBarRef}
          onResize={() => setShowDiagnostics(!statusBarRef.current!.isCollapsed())}
          groupResizeBehavior="preserve-pixel-size"
        >
          <StatusBar
            docInfo={docInfo}
            showDiagnostics={showDiagnostics}
            setShowDiagnostics={toggleDiagnostics}
          />
        </Panel>
      </Group>
    </div>
  );
};

export { Editor };
