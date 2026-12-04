// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver's questions and notes around a run (cleanup item 13.2): a
// sliding or stacking run's note at its end, with Full Search after
// optimized paths found nothing (decision 0029); at Solve, the search type
// (full, optimized paths, Efficiency mode); at Continue, the mode the paused search was saved in
// (Efficiency mode), whether to carry one saved with it off on in it (as
// the relaxed puzzle where the board has one, carry-text.ts), and
// whether to carry on a search an earlier version saved from the start
// alone (decision 0033); after a run's end,
// what to do when the cache folder cannot be written (decision 0028); and
// when a sliding search stopped because its next move does not fit the
// cache disk, at the stop's note and at Continue, whether to keep going
// with the offload folder (decision 0051).
// What an answer does (a new run, Continue, Abort) is the workspace's,
// through `RunQuestionsHost`.

import type { SolveOptions } from '../../engine/api.generated.ts';
import { EngineError } from '../../engine/errors.ts';
import type { Store } from '../state/store.ts';
import { askChoice, tell, VIEW_LOGS } from '../shell/dialog.ts';
import type { DialogButton } from '../shell/dialog.ts';
import { prefs } from '../shell/prefs.ts';
import {
  chooseCacheFolder,
  chooseOffloadFolder,
  openSettings,
  useCacheFreeSpace,
  useOffloadWhenFull,
} from '../shell/settings.ts';
import { flash, reportError } from '../shell/status.ts';
import { carryButtons, carryQuestion, keptBeside, noteWithAdvice } from './carry-text.ts';
import type { ResumeAdvice } from './carry-text.ts';
import { LABEL } from './option-text.ts';
import { offloadOfferText } from './offload-offer.ts';
import type { OffloadPlace, SlideDiskStop } from './offload-offer.ts';
import { noteIsTrouble } from './problem-note.ts';
import { searchTypeText } from './search-type.ts';
import type { SearchType } from './search-type.ts';
import { continueMode, withEfficiency } from './settings.ts';
import type { Family } from './settings.ts';

/** What the questions read of the workspace, and the runs an answer starts. */
export interface RunQuestionsHost {
  readonly store: Pick<Store, 'generation' | 'snapshot' | 'engine'>;
  /** Resolves when a problem's run has ended. */
  whenEnded(problem: string): Promise<unknown>;
  /** Whether the autosave carries a problem's run on (its pause is not the user's). */
  carriesOn(problem: string): boolean;
  family(): Family;
  /** Whether a run call is under way (Solve, Continue, Pause, Abort). */
  calling(): boolean;
  /** Full Search: solve the problem again, searching every stop. */
  searchFully(problem: string): Promise<void>;
  /** Continue the problem's paused solve with the options it was started with. */
  carryOn(problem: string): Promise<void>;
  /** Abort the problem's solve. */
  abortSolve(problem: string): Promise<void>;
}

/** The questions and notes of the Solver's runs. */
export class RunQuestions {
  private readonly host: RunQuestionsHost;
  /** Problems whose cache folder question is open (askFolder): asked once at a time. */
  private readonly askingFolder = new Set<string>();

  constructor(host: RunQuestionsHost) {
    this.host = host;
  }

  /**
   * A sliding or stacking run's note when it ends (the original's
   * bt_message of the solver note): whether a missing solution is proven,
   * the search gave up at a limit, or (a stacking search paused) where it
   * was saved. Not for a pause to autosave, which carries on (a pause the
   * user asked for meanwhile is told).
   */
  async tellNote(problem: string): Promise<void> {
    const store = this.host.store;
    const gen = store.generation;
    await this.host.whenEnded(problem);
    if (gen !== store.generation || this.host.carriesOn(problem)) {
      return;
    }
    try {
      const st = await store.engine.call('solve.status', { problem });
      if (st.note === null || gen !== store.generation) {
        return;
      }
      if (this.host.family() === 'sliding') {
        // stopped before a move the cache disk has no room for (decision 0051)
        if (st.slideDiskStop?.offload === true && st.state === 'paused') {
          await this.offerOffload(problem, st.note, st.slideDiskStop, 'note');
          return;
        }
        const p = await store.engine.call('problem.get', { problem });
        if (gen !== store.generation) {
          return;
        }
        if (p.slideGrid > 0 && p.solutions === 0 && p.state === 'solved') {
          await this.offerFullSearch(problem, st.note);
          return;
        }
      }
      tell(noteWithAdvice(st.note), noteIsTrouble(st.note));
    } catch (e) {
      if (!(e instanceof EngineError) || e.errc !== 'not_found') {
        reportError(e, 'The solver’s note could not be read');
      }
    }
  }

  /**
   * A sliding search stopped, saved, because its next move does not fit the
   * cache disk, and the offload folder would let it go on (solve.status's
   * slideDiskStop, decision 0051): keep going with it (the folder chosen
   * first when none is set; slideOffloadWhenFull turned on), or stop. At
   * the note a yes continues the solve; at Continue (`at` 'continue') it
   * answers true, a plain Continue false, Cancel null.
   */
  async offerOffload(
    problem: string,
    note: string | null,
    stop: SlideDiskStop,
    at: 'note' | 'continue',
  ): Promise<boolean | null> {
    const gen = this.host.store.generation;
    const info = await window.slApp.offloadFolder();
    // (the demo has no offload folder: nothing to offer)
    if (info === null) {
      if (at === 'note' && note !== null) {
        tell(note, noteIsTrouble(note));
      }
      return false;
    }
    const place: OffloadPlace | null =
      info.folder === null ? null : { folder: info.folder, free: info.use?.free ?? null };
    const text = `${note === null ? '' : `${note}\n\n`}${offloadOfferText(stop, place)}`;
    const keep = {
      key: 'offload',
      label: place === null ? 'Choose Offload Folder…' : 'Keep Going (Slower)',
      kind: 'pri' as const,
      default: true,
      tip:
        place === null
          ? 'Choose a folder on another disk, then keep going with the older moves there'
          : 'Keep going with the older moves in the offload folder',
    };
    const k = await askChoice(
      'offloadOffer',
      'Cache Disk Full',
      text,
      at === 'note'
        ? [
            {
              key: 'stop',
              label: 'Stop',
              tip: 'Leave the solve paused: free some disk space, then Continue',
            },
            keep,
          ]
        : [
            { key: 'cancel', label: 'Cancel', tip: 'Leave the solve paused' },
            { key: 'plain', label: 'Continue', tip: 'Continue without the offload folder' },
            keep,
          ],
    );
    if (gen !== this.host.store.generation) {
      return null;
    }
    if (k !== 'offload') {
      return k === 'plain' ? false : null;
    }
    if (place === null && !(await chooseOffloadFolder())) {
      return null;
    }
    try {
      await useOffloadWhenFull();
    } catch (e) {
      reportError(e, 'The setting was not taken');
      return null;
    }
    if (at === 'note' && !this.host.calling()) {
      await this.host.carryOn(problem);
    }
    return true;
  }

  /**
   * Optimized paths found no solution (decision 0029): the note, and a
   * full search of every stop offered in its place.
   */
  private async offerFullSearch(problem: string, note: string): Promise<void> {
    const gen = this.host.store.generation;
    const k = await askChoice('optimizedNoPath', 'No Solution with Optimized Paths', note, [
      { key: 'ok', label: 'OK' },
      {
        key: 'full',
        label: 'Full Search',
        kind: 'pri',
        default: true,
        tip: 'Solve again, searching every stop',
      },
    ]);
    if (k !== 'full' || gen !== this.host.store.generation || this.host.calling()) {
      return;
    }
    await this.host.searchFully(problem);
  }

  /**
   * Continue on a sliding puzzle (sliding.resumeAdvice): the options the
   * paused search goes on with, or null when a question was canceled or
   * dismissed (the solve stays paused). A paused search goes on in the mode
   * it was saved in: Efficiency mode on or off as its saved search was made,
   * whatever the box says now. One saved with the mode off, Continue with
   * the box on, asks whether to carry it on in the mode (windowFromSaved:
   * made from the saved search, as the relaxed puzzle where the board has
   * one, the saved search deleted by the new search once it no longer
   * needs it: askEfficiency) or as it was; not one an earlier version saved
   * from the start alone, which the mode cannot take up. One of the mode
   * whose path was refused with that saved search still beside it (its
   * note says so) goes back to that one with the box off. And a search an
   * earlier version saved from the start alone, where a new search would go
   * from both ends (decision 0033), asks whether to carry it on so, saying
   * that Abort, then Solve, uses the far faster search.
   */
  async askContinue(problem: string, options: SolveOptions): Promise<SolveOptions | null> {
    // paused because the next move did not fit the cache disk, and the
    // offload folder is not used for it yet: offered first (decision 0051)
    let note: string | null = null;
    try {
      const st = await this.host.store.engine.call('solve.status', { problem });
      note = st.note;
      const info = st.slideDiskStop?.offload === true ? await window.slApp.offloadFolder() : null;
      if (
        st.slideDiskStop?.offload === true &&
        (!prefs.slideOffloadWhenFull || info?.folder === null)
      ) {
        if ((await this.offerOffload(problem, null, st.slideDiskStop, 'continue')) === null) {
          return null;
        }
      }
    } catch (e) {
      if (!(e instanceof EngineError) || e.errc !== 'not_found') {
        reportError(e, 'The solve’s state could not be read');
      }
    }
    const advise = (o: SolveOptions): Promise<ResumeAdvice | null> =>
      this.host.store.engine
        .call('sliding.resumeAdvice', { problem, options: o })
        .catch((e: unknown) => {
          reportError(e, 'The saved search could not be looked at');
          return null;
        });
    let advice = await advise(options);
    if (advice === null) {
      return options;
    }
    let o = options;
    // (the mode plays a part only with nested slides, which solveOptions
    // asks of it, and on a grid: optimized paths)
    const boxOn = options.sliding?.efficiency === true && options.sliding.optimizedPaths === true;
    const mode = continueMode(advice.savedAs, boxOn);
    // a search of the mode refused at its meeting while the search that kept
    // every level it was made from is still there (its note says so): with
    // the box off that one is carried on, as the engine allows
    const backToKept = mode === 'efficiency' && !boxOn && note !== null && keptBeside(note);
    if (backToKept) {
      o = withEfficiency(options, false);
      flash(
        `Carried on with ${LABEL.efficiency} off: the paused search that kept every level`,
        4000,
      );
    } else if (mode === 'efficiency' || mode === 'window') {
      o = withEfficiency(options, true, mode === 'window');
    } else if (mode === 'off' || mode === 'ask') {
      o = withEfficiency(options, false);
    }
    if (mode === 'ask') {
      // not a search an earlier version saved from the start alone: the
      // mode takes up only one from both ends
      const off = await advise(o);
      if (off === null) {
        return o;
      }
      advice = off;
      if (!off.fromStartAlone) {
        const inMode = await this.askEfficiency(off, () => advise(o));
        if (inMode === null) {
          return null;
        }
        if (inMode) {
          o = withEfficiency(options, true, true);
        }
      }
    }
    if (
      !backToKept &&
      o.sliding?.efficiency !== options.sliding?.efficiency &&
      advice.savedAs !== 'full'
    ) {
      flash(
        `Carried on with ${LABEL.efficiency} ${o.sliding?.efficiency === true ? 'on' : 'off'}, as the paused search was saved`,
        4000,
      );
    }
    if (o !== options && advice.savedAs !== 'full') {
      const again = await advise(o);
      if (again === null) {
        return o;
      }
      advice = again;
    }
    if (!advice.fromStartAlone) {
      return o;
    }
    const k = await askChoice(
      'fromStartAlone',
      'Carry On the Slower Search?',
      'This solve was paused in an earlier version, which searched from the start only. This version searches from the start and from the goal until the two meet, which is far faster: a solve of hours can take seconds.\n\nThe saved search can only be carried on as it began, from the start alone. To use the faster search instead, press Cancel, then Abort and Solve: Abort throws the saved search away, and Solve begins a new search from both ends.\n\nCarrying on is only reasonable when the search has already run for a long time and is likely very close to its end.',
      [
        {
          key: 'cancel',
          label: 'Cancel',
          kind: 'pri',
          default: true,
          tip: 'Leave the solve paused (Abort, then Solve, searches again from both ends)',
        },
        {
          key: 'continue',
          label: 'Continue',
          tip: 'Carry on the saved search to its end, from the start alone',
        },
      ],
    );
    return k === 'continue' ? o : null;
  }

  /**
   * Continue with Efficiency mode on, of a search saved with it off
   * (docs/SLIDE-RELAXED-SWITCH-PLAN.md, stage 7): what the mode would make
   * of it, from resumeAdvice's carryOn and carry (`first`; `again` asks
   * once more): true to carry it on in the mode, false to carry it on as it
   * was, null when canceled. With no room for the levels it writes again,
   * the mode is grayed and, where the disk has the room, Use Free Space
   * holds the cache disk by the free space left and asks again, or Disk
   * Settings… opens the disk's settings.
   */
  private async askEfficiency(
    first: ResumeAdvice,
    again: () => Promise<ResumeAdvice | null>,
  ): Promise<boolean | null> {
    let advice = first;
    for (;;) {
      const gen = this.host.store.generation;
      const use = await window.slApp.cacheUse().catch(() => null);
      const q = carryQuestion(advice, { by: prefs.slideDiskBy, free: use?.free ?? null });
      const k = await askChoice('efficiencyFromSaved', q.title, q.text, carryButtons(q));
      if (gen !== this.host.store.generation) {
        return null;
      }
      if (k === 'freeSpace') {
        try {
          await useCacheFreeSpace();
        } catch (e) {
          reportError(e, 'The setting was not taken');
          return null;
        }
        const next = await again();
        if (next === null) {
          return null;
        }
        advice = next;
        continue;
      }
      if (k === 'settings') {
        openSettings('perf');
        return null;
      }
      return k === null || k === 'cancel' ? null : k === 'efficiency';
    }
  }

  /**
   * Solve on a sliding puzzle whose Automatically use optimized paths is
   * off (decision 0029): when the board fits a grid (sliding.gridAdvice),
   * which search this solve makes: every stop, the grid's stops, or, with
   * nested slides, Efficiency mode (decision 0049) on the grid's stops.
   * 'full' too when the board fits no grid; null when the question was
   * canceled. `options` are the Solver's: nested slides decide whether
   * Efficiency mode is offered, and its box which choice is the default.
   */
  async askSearchType(problem: string, options: SolveOptions): Promise<SearchType | null> {
    let advice;
    try {
      advice = await this.host.store.engine.call('sliding.gridAdvice', { problem });
    } catch (e) {
      reportError(e, 'The board could not be looked at for optimized paths');
      return 'full';
    }
    if (advice.grid === 0) {
      return 'full';
    }
    const nested = options.sliding?.nestedSlides === true;
    const pick: SearchType =
      nested && options.sliding?.efficiency === true ? 'efficiency' : 'optimized';
    const buttons: DialogButton[] = [
      { key: 'cancel', label: 'Cancel', tip: 'Solve nothing' },
      {
        key: 'full',
        label: 'Full Search',
        tip: 'Search every stop: the fewest moves, or proof that there is no solution',
      },
      {
        key: 'optimized',
        label: 'Optimized Paths',
        tip: 'Search only the stops on the grid, for this solve',
      },
    ];
    if (nested) {
      buttons.push({
        key: 'efficiency',
        label: 'Efficiency Mode',
        tip: 'Search the stops on the grid in Efficiency mode, for this solve',
      });
    }
    for (const b of buttons) {
      if (b.key === pick) {
        b.kind = 'pri';
        b.default = true;
      }
    }
    const k = await askChoice(
      'searchType',
      'Choose Search Type',
      searchTypeText(advice.grid, advice.stops, advice.gridStops, nested),
      buttons,
    );
    return k === 'full' || k === 'optimized' || k === 'efficiency' ? k : null;
  }

  /**
   * A sliding or stacking run that paused before its search began because
   * its cache folder could not be written (decision 0028; a drive that is
   * gone, a folder without write access): whether to choose another cache
   * folder, try again with the folder as it is, or abort the solve. Asked
   * after any run's end (a run of another problem, one the autosave carried
   * on); Escape leaves the solve paused for Continue.
   */
  async askFolder(problem: string): Promise<void> {
    const store = this.host.store;
    const gen = store.generation;
    if (this.askingFolder.has(problem)) {
      return;
    }
    this.askingFolder.add(problem);
    try {
      let st;
      try {
        st = await store.engine.call('solve.status', { problem });
      } catch (e) {
        if (!(e instanceof EngineError) || e.errc !== 'not_found') {
          reportError(e, 'The solve’s state could not be read');
        }
        return;
      }
      const f = st.folderFailure;
      if (f === null || st.state !== 'paused') {
        return;
      }
      const p = store.snapshot?.problems.find((q) => q.id === problem);
      const name = p === undefined ? 'the problem' : p.name !== '' ? p.name : `problem ${p.label}`;
      for (;;) {
        if (gen !== store.generation) {
          return;
        }
        const k = await askChoice(
          'cacheUnwritable',
          'Cache Folder Can’t Be Written',
          `The solve of ${name} is paused before its search began: the search can’t write its files in the cache folder.\n\n${f.folder}: ${f.reason}.\n\nChoose another cache folder, try again with the cache folder as it is (once its drive is back, say), or abort the solve.`,
          [
            VIEW_LOGS,
            {
              key: 'abort',
              label: 'Abort Solve',
              kind: 'danger',
              tip: 'Throw the solve away: its solutions and its paused state',
            },
            {
              key: 'retry',
              label: 'Try Again',
              tip: 'Continue the solve with the cache folder as it is',
            },
            {
              key: 'choose',
              label: 'Choose Folder…',
              kind: 'pri',
              default: true,
              tip: 'Choose another cache folder in Settings, then continue the solve',
            },
          ],
        );
        if (gen !== store.generation) {
          return;
        }
        if (k === 'choose' && !(await chooseCacheFolder())) {
          // not changed (canceled, or refused): asked again
          continue;
        }
        if (k === 'choose' || k === 'retry') {
          await this.host.carryOn(problem);
        } else if (k === 'abort') {
          await this.host.abortSolve(problem);
        } else {
          flash('The solve stays paused: Continue tries again');
        }
        return;
      }
    } finally {
      this.askingFolder.delete(problem);
    }
  }
}
