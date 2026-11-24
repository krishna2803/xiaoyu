// dominator tree and dominance frontiers, mem2reg and cse use these

#pragma once

#include "ir/ir.hh"

#include <unordered_map>
#include <vector>

namespace xiaoyu::optim {

// dominators, frontiers and predecessors of the reachable blocks
class DominatorTree {
public:
  explicit DominatorTree(const ir::Function &function);

  bool reachable(const ir::BasicBlock *block) const;
  // nullptr for the entry block
  const ir::BasicBlock *idom(const ir::BasicBlock *block) const;
  bool dominates(const ir::BasicBlock *a, const ir::BasicBlock *b) const;

  const std::vector<const ir::BasicBlock *> &
  children(const ir::BasicBlock *block) const;
  const std::vector<const ir::BasicBlock *> &
  frontier(const ir::BasicBlock *block) const;
  const std::vector<const ir::BasicBlock *> &
  predecessors(const ir::BasicBlock *block) const;
  const ir::BasicBlock *entry() const { return order_.front(); }

private:
  // what is known about one block
  struct Node {
    unsigned postorder = 0;
    unsigned pre = 0;
    unsigned post = 0;
    const ir::BasicBlock *idom = nullptr;
    std::vector<const ir::BasicBlock *> preds;
    std::vector<const ir::BasicBlock *> children;
    std::vector<const ir::BasicBlock *> frontier;
  };

  const ir::BasicBlock *intersect(const ir::BasicBlock *a,
                                  const ir::BasicBlock *b) const;

  std::vector<const ir::BasicBlock *> order_;
  std::unordered_map<const ir::BasicBlock *, Node> nodes_;
};

} // namespace xiaoyu::optim
