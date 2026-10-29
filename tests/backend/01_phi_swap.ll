; phis reading each other in the same block, and forward references.
; a, b = b, a + b has to see the old a and b

@.fmt = private unnamed_addr constant [10 x i8] c"%d %d %d\0A\00"

define i32 @main() {
entry:
  br label %loop

loop:
  %a = phi i32 [ 0, %entry ], [ %b, %loop ]
  %b = phi i32 [ 1, %entry ], [ %sum, %loop ]
  %i = phi i32 [ 0, %entry ], [ %next, %loop ]
  %x = phi i32 [ 7, %entry ], [ %y, %loop ]
  %y = phi i32 [ 9, %entry ], [ %x, %loop ]
  %sum = add i32 %a, %b
  %next = add nuw nsw i32 %i, 1
  %done = icmp eq i32 %next, 10
  br i1 %done, label %exit, label %loop

exit:
  %r = call i32 (ptr, ...) @printf(ptr @.fmt, i32 %b, i32 %x, i32 %y)
  ret i32 0
}

declare i32 @printf(ptr, ...)
