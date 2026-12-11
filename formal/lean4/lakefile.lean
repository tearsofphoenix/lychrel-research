import Lake
open Lake DSL

package lychrel where
  moreLeanArgs := #["-DautoImplicit=false"]

@[default_target]
lean_lib Lychrel where
  roots := #[`Lychrel]
