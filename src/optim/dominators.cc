// dominator tree and frontiers

#include "optim/dominators.hh"

#include <algorithm>
#include <utility>

namespace xiaoyu::optim {
namespace {

const std::vector<const ir::BasicBlock *> kNone;

std::vector<const ir::BasicBlock *> successors(const ir::BasicBlock *block) {
  std::vector<const ir::BasicBlock *> next;
  if (const ir::Instruction *terminator = block->terminator()) {
    for (const ir::BasicBlock *target : terminator->targets) {
      if (std::find(next.begin(), next.end(), target) == next.end()) {
        next.push_back(target);
      }
    }
  }
  return next;
}

} // namespace

// cooper, harvey and kennedy's "a simple, fast dominance algorithm".
// blocks are numbered in postorder, each idom is guessed from one
// predecessor and intersected with the rest by walking up the tree,
// repeated in reverse postorder until nothing moves (two or three
// sweeps). a block's frontier is where its dominance stops, which is
// where mem2reg puts phis
DominatorTree::DominatorTree(const ir::Function &function) {
  const ir::BasicBlock *entry = function.blocks.front().get();

  std::vector<std::pair<const ir::BasicBlock *, std::size_t>> stack{{entry, 0}};
  std::unordered_map<const ir::BasicBlock *,
                     std::vector<const ir::BasicBlock *>>
      next;
  nodes_[entry];
  next[entry] = successors(entry);
  std::vector<const ir::BasicBlock *> postorder;
  while (!stack.empty()) {
    auto &[block, index] = stack.back();
    if (index < next[block].size()) {
      const ir::BasicBlock *target = next[block][index++];
      if (!nodes_.contains(target)) {
        nodes_[target];
        next[target] = successors(target);
        stack.emplace_back(target, 0);
      }
      continue;
    }
    nodes_[block].postorder = static_cast<unsigned>(postorder.size());
    postorder.push_back(block);
    stack.pop_back();
  }
  order_.assign(postorder.rbegin(), postorder.rend());

  for (const ir::BasicBlock *block : order_) {
    for (const ir::BasicBlock *target : next[block]) {
      nodes_[target].preds.push_back(block);
    }
  }

  nodes_[entry].idom = entry;
  bool changed = true;
  while (changed) {
    changed = false;
    for (const ir::BasicBlock *block : order_) {
      if (block == entry) {
        continue;
      }
      const ir::BasicBlock *guess = nullptr;
      for (const ir::BasicBlock *pred : nodes_[block].preds) {
        if (nodes_[pred].idom == nullptr) {
          continue;
        }
        guess = guess == nullptr ? pred : intersect(pred, guess);
      }
      if (nodes_[block].idom != guess) {
        nodes_[block].idom = guess;
        changed = true;
      }
    }
  }

  for (const ir::BasicBlock *block : order_) {
    if (block != entry) {
      nodes_[nodes_[block].idom].children.push_back(block);
    }
    const auto &preds = nodes_[block].preds;
    if (preds.size() < 2) {
      continue;
    }
    for (const ir::BasicBlock *pred : preds) {
      for (const ir::BasicBlock *runner = pred; runner != nodes_[block].idom;
           runner = nodes_[runner].idom) {
        auto &frontier = nodes_[runner].frontier;
        if (std::find(frontier.begin(), frontier.end(), block) ==
            frontier.end()) {
          frontier.push_back(block);
        }
      }
    }
  }
  nodes_[entry].idom = nullptr;

  // pre and post numbers on the tree make dominates() two comparisons
  unsigned clock = 0;
  std::vector<std::pair<const ir::BasicBlock *, std::size_t>> walk{{entry, 0}};
  nodes_[entry].pre = clock++;
  while (!walk.empty()) {
    auto &[block, index] = walk.back();
    const auto &kids = nodes_[block].children;
    if (index < kids.size()) {
      const ir::BasicBlock *child = kids[index++];
      nodes_[child].pre = clock++;
      walk.emplace_back(child, 0);
      continue;
    }
    nodes_[block].post = clock++;
    walk.pop_back();
  }
}

const ir::BasicBlock *DominatorTree::intersect(const ir::BasicBlock *a,
                                               const ir::BasicBlock *b) const {
  while (a != b) {
    while (nodes_.at(a).postorder < nodes_.at(b).postorder) {
      a = nodes_.at(a).idom;
    }
    while (nodes_.at(b).postorder < nodes_.at(a).postorder) {
      b = nodes_.at(b).idom;
    }
  }
  return a;
}

bool DominatorTree::reachable(const ir::BasicBlock *block) const {
  return nodes_.contains(block);
}

const ir::BasicBlock *DominatorTree::idom(const ir::BasicBlock *block) const {
  auto it = nodes_.find(block);
  return it == nodes_.end() ? nullptr : it->second.idom;
}

bool DominatorTree::dominates(const ir::BasicBlock *a,
                              const ir::BasicBlock *b) const {
  auto x = nodes_.find(a);
  auto y = nodes_.find(b);
  if (x == nodes_.end() || y == nodes_.end()) {
    return false;
  }
  return x->second.pre <= y->second.pre && y->second.post <= x->second.post;
}

const std::vector<const ir::BasicBlock *> &
DominatorTree::children(const ir::BasicBlock *block) const {
  auto it = nodes_.find(block);
  return it == nodes_.end() ? kNone : it->second.children;
}

const std::vector<const ir::BasicBlock *> &
DominatorTree::frontier(const ir::BasicBlock *block) const {
  auto it = nodes_.find(block);
  return it == nodes_.end() ? kNone : it->second.frontier;
}

const std::vector<const ir::BasicBlock *> &
DominatorTree::predecessors(const ir::BasicBlock *block) const {
  auto it = nodes_.find(block);
  return it == nodes_.end() ? kNone : it->second.preds;
}

} // namespace xiaoyu::optim
