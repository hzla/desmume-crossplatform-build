#	Copyright (C) 2016 DeSmuME team
#
#	This file is free software: you can redistribute it and/or modify
#	it under the terms of the GNU General Public License as published by
#	the Free Software Foundation, either version 2 of the License, or
#	(at your option) any later version.
#
#	This file is distributed in the hope that it will be useful,
#	but WITHOUT ANY WARRANTY; without even the implied warranty of
#	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#	GNU General Public License for more details.
#
#	You should have received a copy of the GNU General Public License
#	along with the this software.  If not, see <http://www.gnu.org/licenses/>.

set -eu
cat > "${SRCROOT}/../../scmrev.h" <<'EOF'
#define SCM_REV_STR "0"
#define SCM_DESC_STR "Source release"
#define SCM_BRANCH_STR "unknown"
#define SCM_IS_MASTER 0
EOF
