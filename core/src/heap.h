#pragma once

#include "core/src/array.h"

#include <stdint.h>
#include <stdlib.h>

// The children of item i start at HEAP_ARITY * i + 1.
constexpr size_t HEAP_ARITY = 4;

// Smaller keys go first. Equal keys are ordered by value.
typedef struct {
  uint64_t key;
  size_t value;
} tape_heap_item;

// Growable heap with the smallest item first.
typedef struct {
  tape_heap_item* items;
  size_t size;     // items used
  size_t capacity; // items allocated
} tape_heap;

static inline bool tape_heap_less(const tape_heap_item a, const tape_heap_item b) {
  return a.key != b.key ? a.key < b.key : a.value < b.value;
}

// Return false if out of memory.
[[nodiscard]] static inline bool tape_heap_push(tape_heap* const heap, const tape_heap_item item) {
  if (heap->size == heap->capacity) {
    const size_t capacity = heap->capacity ? 2 * heap->capacity : 16;
    tape_heap_item* const items = realloc_array(heap->items, capacity, sizeof(*items));
    if (!items) {
      return false;
    }
    heap->items = items;
    heap->capacity = capacity;
  }
  // Move larger parents down to make room for the item.
  size_t i = heap->size++;
  while (i > 0) {
    const size_t parent = (i - 1) / HEAP_ARITY;
    if (!tape_heap_less(item, heap->items[parent])) {
      break;
    }
    heap->items[i] = heap->items[parent];
    i = parent;
  }
  heap->items[i] = item;
  return true;
}

// Replace the first item. The heap must not be empty.
static inline void tape_heap_replace(tape_heap* const heap, const tape_heap_item item) {
  // Move smaller children up to make room for the item.
  size_t i = 0;
  while (true) {
    const size_t child = HEAP_ARITY * i + 1;
    if (child >= heap->size) {
      break;
    }
    size_t first = child;
    for (size_t j = child + 1; j < child + HEAP_ARITY && j < heap->size; ++j) {
      if (tape_heap_less(heap->items[j], heap->items[first])) {
        first = j;
      }
    }
    if (!tape_heap_less(heap->items[first], item)) {
      break;
    }
    heap->items[i] = heap->items[first];
    i = first;
  }
  heap->items[i] = item;
}

// Remove the first item. The heap must not be empty.
static inline void tape_heap_pop(tape_heap* const heap) {
  const tape_heap_item last = heap->items[--heap->size];
  if (heap->size) {
    tape_heap_replace(heap, last);
  }
}

static inline void tape_heap_free(tape_heap* const heap) {
  free(heap->items);
  *heap = (tape_heap){};
}
