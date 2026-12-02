#include "board.h"
#include "persist.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  uint8_t marked[BOARD_CAPACITY];
  Board shape = {.width=4,.height=3,.cell={
    0,0,1,2,
    LOCK,1,2,3,
    3,4,3,3
  }};
  Match match = board_match(&shape,marked);
  assert(match.removed == 6 && match.points == 60);
  assert(marked[4] && !marked[2]);
  assert(!board_can_shift(&shape,(Shift){true,0,1}));
  assert(!board_can_shift(&shape,(Shift){false,1,1}));
  Board edge = {.width=3,.height=2,.cell={0,1,0,2,3,0}};
  assert(!board_match(&edge,marked).removed);

  uint32_t seed = 12345, replay = seed;
  Board board, reproduced;
  board_new(&board,&seed);
  board_new(&reproduced,&replay);
  assert(seed == replay && !memcmp(&board,&reproduced,sizeof board));
  for (int i = 0; i < 200; ++i) {
    Shift hint;
    assert(!board_match(&board,marked).removed && board_hint(&board,&hint));
    Board shifted = board;
    board_shift(&shifted,(Shift){hint.column,hint.line,hint.delta + SIDE * 100});
    assert(board_match(&shifted,marked).removed);
    int distance[BOARD_CAPACITY];
    board_drop(&shifted,marked,distance,&seed);
    for (int j = 0; j < CELLS; ++j) {
      assert((shifted.cell[j] & ~LOCK) < TYPES);
      assert(distance[j] >= 0 && distance[j] <= SIDE);
      board.cell[j] |= LOCK;
    }
    assert(!board_hint(&board,NULL));
    board_shuffle(&board,&seed);
    for (int j = 0; j < CELLS; ++j) assert(!(board.cell[j] & LOCK));
    assert(board_add_lock(&board,&seed));
  }
  board_new(&board,&seed);
  Run a = {.board=board,.score=330,.removed=26,.random=seed,.level=1,.reshuffles=3};
  Run b;
  assert(run_write(CLASSIC,&a));
  a.score = 660;
  assert(run_write(CLASSIC,&a) && run_read(CLASSIC,&b) && b.score == 660);
  assert(!run_read(ENDLESS,&b));
  FILE *file = fopen("CLASSIC.SAV","wb");
  assert(file && fputs("broken",file) >= 0 && !fclose(file));
  assert(run_read(CLASSIC,&b) && b.score == 330 && b.random == a.random);
  assert(!memcmp(b.board.cell,a.board.cell,CELLS));
  assert(run_write(CLASSIC,NULL) && !run_read(CLASSIC,&b));
  Settings options = {0,5,10,1,9}, restored;
  assert(settings_write(&options));
  settings_read(&restored);
  assert(!memcmp(&options,&restored,sizeof options));
  Score list[MAX_SCORES] = {0}, loaded[MAX_SCORES];
  Score entry = {.score=325,.level=4,.initials="DOS"};
  scores_insert(list,scores_rank(list,entry.score),&entry);
  assert(scores_write(CLASSIC,list));
  scores_read(CLASSIC,loaded);
  assert(loaded[0].score == 325 && !strcmp(loaded[0].initials,"DOS"));
  scores_read(ENDLESS,loaded);
  assert(!loaded[0].score);
  puts("Slime rules and persistence: passed");
}
